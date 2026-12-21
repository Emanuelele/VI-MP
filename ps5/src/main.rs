//! vimp-ps5-bridge <server[:port]> [--name NAME] [--key FILE] [--password TEXT] [--ps5 IP[:30181]]
//!                 [--listen 0.0.0.0:30180] [--seconds N] [--args FILE]
//!
//! Joins a VI:MP server for the player of a jailbroken PS5 on this network (docs/PS5.md). With no argument it reads
//! them from `args.txt` beside it, one per line (`#` starts a comment).

use std::net::{SocketAddr, ToSocketAddrs, UdpSocket};
use std::path::PathBuf;
use std::time::{Duration, Instant};

use vimp_ps5_bridge::bridge::Bridge;
use vimp_ps5_bridge::sxb1;

struct Args {
    server: String,
    name: String,
    key: PathBuf,
    password: Option<String>,
    ps5: Option<SocketAddr>,
    listen: String,
    seconds: Option<u64>,
}

const USAGE: &str = "usage: vimp-ps5-bridge <server[:port]> [--name NAME] [--key FILE] [--password TEXT] [--ps5 IP[:30181]]\n                       [--listen 0.0.0.0:30180] [--seconds N] [--args FILE]";

/// One argument a line, `#` to the end of a line is a comment.
fn read_args_file(path: &str) -> Result<Vec<String>, String> {
    let text = std::fs::read_to_string(path).map_err(|e| format!("{path}: {e}"))?;
    Ok(text.lines().map(|l| l.split('#').next().unwrap_or("").trim().to_string()).filter(|l| !l.is_empty()).collect())
}

fn parse(mut list: Vec<String>) -> Result<Args, String> {
    if list.is_empty() && std::path::Path::new("args.txt").exists() {
        list = read_args_file("args.txt")?;
    }
    let mut a = Args {
        server: String::new(),
        name: "PS5".into(),
        key: "ps5.key".into(),
        password: None,
        ps5: None,
        listen: format!("0.0.0.0:{}", sxb1::BRIDGE_PORT),
        seconds: None,
    };
    let mut it = list.into_iter();
    while let Some(arg) = it.next() {
        let mut val = || it.next().ok_or_else(|| format!("{arg} needs a value"));
        match arg.as_str() {
            "--name" => a.name = val()?,
            "--key" => a.key = val()?.into(),
            "--password" => a.password = Some(val()?),
            "--listen" => a.listen = val()?,
            "--seconds" => a.seconds = Some(val()?.parse().map_err(|_| "--seconds: a number")?),
            "--ps5" => {
                let v = val()?;
                let v = if v.contains(':') { v } else { format!("{v}:{}", sxb1::KNOCK_PORT) };
                a.ps5 = Some(v.parse().map_err(|_| format!("--ps5: not an address: {v}"))?);
            }
            "--args" => {
                let file = val()?;
                let mut l = read_args_file(&file)?;
                l.extend(it);
                return parse(l);
            }
            "-h" | "--help" => return Err(String::new()),
            s if s.starts_with("--") => return Err(format!("unknown option {s}")),
            s => a.server = s.to_string(),
        }
    }
    if a.server.is_empty() {
        return Err("no server given".into());
    }
    Ok(a)
}

/// The install's key of this PS5 (its `license:` on servers): kept in a file, made on the first run.
fn key(path: &PathBuf) -> String {
    if let Ok(k) = std::fs::read_to_string(path) {
        let k = k.trim();
        if (16..=64).contains(&k.len()) && k.bytes().all(|c| c.is_ascii_alphanumeric()) {
            return k.to_string();
        }
    }
    use std::hash::{BuildHasher, Hasher};
    // std's RandomState is seeded from the system's randomness each time it is made.
    let k: String = (0..4)
        .map(|i| {
            let mut h = std::collections::hash_map::RandomState::new().build_hasher();
            h.write_u64(i);
            format!("{:016x}", h.finish())
        })
        .collect();
    match std::fs::write(path, &k) {
        Ok(()) => println!("made a new key in {}", path.display()),
        Err(e) => eprintln!("cannot keep the key in {}: {e} (a new one next time)", path.display()),
    }
    k
}

fn main() {
    let a = match parse(std::env::args().skip(1).collect()) {
        Ok(a) => a,
        Err(e) => {
            if !e.is_empty() {
                eprintln!("{e}");
            }
            eprintln!("{USAGE}");
            std::process::exit(2)
        }
    };
    let with_port = if a.server.rsplit_once(':').is_some_and(|(_, p)| p.parse::<u16>().is_ok()) {
        a.server.clone()
    } else {
        format!("{}:{}", a.server, vimp_proto::DEFAULT_PORT)
    };
    let server: SocketAddr = match with_port.to_socket_addrs().ok().and_then(|mut i| i.next()) {
        Some(s) => s,
        None => {
            eprintln!("cannot find the server {with_port}");
            std::process::exit(1)
        }
    };
    let to_server = UdpSocket::bind(if server.is_ipv6() { "[::]:0" } else { "0.0.0.0:0" }).expect("a socket for the server");
    to_server.set_nonblocking(true).expect("nonblocking");
    let link = UdpSocket::bind(&a.listen).unwrap_or_else(|e| {
        eprintln!("cannot listen for the PS5 on {}: {e}", a.listen);
        std::process::exit(1)
    });
    link.set_nonblocking(true).expect("nonblocking");

    let mut b = Bridge::new(&a.name, Some(key(&a.key)));
    b.label = format!("VI:MP {with_port}");
    if let Some(pw) = &a.password {
        b.cl.password = pw.clone();
    }
    println!("{} -> {server}; the PS5 on {}{}", b.cl.name, a.listen, a.ps5.map(|p| format!(", knocking on {p}")).unwrap_or_default());

    let start = Instant::now();
    let ms = || start.elapsed().as_millis() as u64 + 1;
    let mut ps5: Option<SocketAddr> = None;
    let mut ps5_at = 0u64;
    let mut last_knock = 0u64;
    let mut refused_at: Option<u64> = None;
    let mut buf = [0u8; 2048];
    loop {
        let now = ms();
        if a.seconds.is_some_and(|s| now / 1000 >= s) {
            for d in b.bye(now) {
                let _ = to_server.send_to(&d, server);
            }
            println!("done: goodbye sent");
            return;
        }
        while let Ok((n, from)) = to_server.recv_from(&mut buf) {
            if from == server {
                b.from_server(&buf[..n], ms());
            }
        }
        while let Ok((n, from)) = link.recv_from(&mut buf) {
            // Only the PS5 named (its address), and once linked only that port until it is quiet for 5 s.
            if a.ps5.is_some_and(|p| p.ip() != from.ip()) {
                continue;
            }
            if ps5.is_some_and(|p| p != from) && now.saturating_sub(ps5_at) < vimp_ps5_bridge::bridge::PS5_QUIET_MS {
                continue;
            }
            if b.from_ps5(&buf[..n], now) {
                if ps5 != Some(from) {
                    println!("PS5 at {from}");
                }
                ps5 = Some(from);
                ps5_at = now;
            }
        }
        if let Some(p) = a.ps5 {
            if now.saturating_sub(last_knock) >= 1000 {
                last_knock = now;
                let _ = link.send_to(&sxb1::knock(), p);
            }
        }
        let out = b.tick(now);
        for d in out.server {
            let _ = to_server.send_to(&d, server);
        }
        if let Some(p) = ps5 {
            for d in out.ps5 {
                let _ = link.send_to(&d, p);
            }
        }
        for l in b.log.drain(..) {
            println!("{l}");
        }
        // Refused: the PS5's status line says why for a few seconds, then the bridge stops.
        match (&b.cl.refused, refused_at) {
            (Some(r), None) => {
                eprintln!("refused: {r}");
                refused_at = Some(now);
            }
            (Some(_), Some(t)) if now.saturating_sub(t) >= 5000 => std::process::exit(1),
            _ => {}
        }
        std::thread::sleep(Duration::from_millis(5));
    }
}
