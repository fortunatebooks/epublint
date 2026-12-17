//! Minimal safe ownership boundary for Rust 2021+ and EPUBLint ABI version 1.
//! Build with rustc --edition=2021 examples/validate.rs -L native=build
use std::{
    ffi::{c_char, c_int, c_void, CStr, CString},
    ptr::NonNull,
};

#[link(name = "epublint")]
extern "C" {
    fn epublint_abi_version() -> u32;
    fn epublint_session_new() -> *mut c_void;
    fn epublint_session_free(session: *mut c_void);
    fn epublint_validate_file(session: *mut c_void, path: *const c_char) -> *mut c_void;
    fn epublint_validate_bytes(session: *mut c_void, data: *const u8, size: usize) -> *mut c_void;
    fn epublint_status(report: *const c_void) -> c_int;
    fn epublint_json(report: *mut c_void) -> *const c_char;
    fn epublint_report_free(report: *mut c_void);
}

// Neither type implements Send or Sync. Keep a Session on one validation worker.
pub struct Session(NonNull<c_void>);
pub struct Report(NonNull<c_void>);

impl Session {
    pub fn new() -> Result<Self, &'static str> {
        if unsafe { epublint_abi_version() } != 1 {
            return Err("unsupported EPUBLint ABI");
        }
        NonNull::new(unsafe { epublint_session_new() })
            .map(Self)
            .ok_or("could not create validation session")
    }

    pub fn file(&mut self, path: &str) -> Result<Report, &'static str> {
        let path = CString::new(path).map_err(|_| "path contains NUL")?;
        let raw = unsafe { epublint_validate_file(self.0.as_ptr(), path.as_ptr()) };
        NonNull::new(raw).map(Report).ok_or("validation failed")
    }

    pub fn bytes(&mut self, book: &[u8]) -> Result<Report, &'static str> {
        let raw = unsafe { epublint_validate_bytes(self.0.as_ptr(), book.as_ptr(), book.len()) };
        NonNull::new(raw).map(Report).ok_or("validation failed")
    }
}

impl Report {
    pub fn status(&self) -> i32 {
        unsafe { epublint_status(self.0.as_ptr()) }
    }

    pub fn json(&mut self) -> Result<&str, &'static str> {
        let raw = unsafe { epublint_json(self.0.as_ptr()) };
        if raw.is_null() {
            return Err("JSON serialization failed");
        }
        // The borrow is tied to this Report, which owns the returned bytes.
        unsafe { CStr::from_ptr(raw) }
            .to_str()
            .map_err(|_| "invalid report encoding")
    }
}

impl Drop for Session {
    fn drop(&mut self) {
        unsafe { epublint_session_free(self.0.as_ptr()) }
    }
}

impl Drop for Report {
    fn drop(&mut self) {
        unsafe { epublint_report_free(self.0.as_ptr()) }
    }
}

fn main() -> Result<std::process::ExitCode, &'static str> {
    let mut session = Session::new()?;
    let mut exit = 0;
    for file in std::env::args().skip(1) {
        let mut report = session.file(&file)?;
        println!("{}", report.json()?);
        exit = exit.max(report.status());
    }
    Ok(std::process::ExitCode::from(exit as u8))
}
