//! Build instructions for this example are in docs/embedding.md.
#[path = "../bindings/rust/epublint.rs"]
pub mod epublint;

use std::process::ExitCode;

fn validate() -> Result<u8, &'static str> {
    let mut session = epublint::Session::new()?;
    let files = std::env::args_os().skip(1);
    if files.len() == 0 {
        return Err("expected one or more EPUB files");
    }
    let mut exit = 0;
    for file in files {
        let mut report = session.file(file.to_str().ok_or("expected a UTF-8 path")?)?;
        println!("{}", report.json()?);
        exit = exit.max(report.status());
    }
    Ok(exit as u8)
}

fn main() -> ExitCode {
    match validate() {
        Ok(exit) => ExitCode::from(exit),
        Err(message) => {
            eprintln!("{message}");
            ExitCode::from(2)
        }
    }
}
