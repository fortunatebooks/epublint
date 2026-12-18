//! Minimal safe ownership boundary for Rust 2021+ and EPUBLint ABI version 1.
//! Include this module in a Rust project and link the shared library. See docs/embedding.md.
use std::{
    ffi::{c_char, c_int, c_void, CStr, CString},
    ptr::NonNull,
};

#[repr(C)]
struct Resource {
    path: *const c_char,
    data: *const u8,
    size: usize,
}

#[cfg_attr(windows, link(name = "epublint_import"))]
#[cfg_attr(not(windows), link(name = "epublint"))]
unsafe extern "C" {
    fn epublint_abi_version() -> u32;
    fn epublint_session_new() -> *mut c_void;
    fn epublint_session_reset(session: *mut c_void);
    fn epublint_session_free(session: *mut c_void);
    fn epublint_validate_file_ex(
        session: *mut c_void,
        path: *const c_char,
        flags: u32,
    ) -> *mut c_void;
    fn epublint_validate_bytes_ex(
        session: *mut c_void,
        data: *const u8,
        size: usize,
        flags: u32,
    ) -> *mut c_void;
    fn epublint_validate_directory(
        session: *mut c_void,
        path: *const c_char,
        flags: u32,
    ) -> *mut c_void;
    fn epublint_validate_resources(
        session: *mut c_void,
        resources: *const Resource,
        count: usize,
        flags: u32,
    ) -> *mut c_void;
    fn epublint_cache_hits(report: *const c_void) -> u32;
    fn epublint_complete(report: *const c_void) -> c_int;
    fn epublint_status(report: *const c_void) -> c_int;
    fn epublint_json(report: *mut c_void) -> *const c_char;
    fn epublint_report_free(report: *mut c_void);
}

// Neither type implements Send or Sync. Keep a Session on one validation worker.
pub struct Session(NonNull<c_void>, u32);
pub struct Report(NonNull<c_void>);

/// Optional per-call checks. Source excerpts can include unpublished text.
#[derive(Default, Debug, Copy, Clone)]
pub struct Options {
    pub excerpts: bool,
    pub accessibility: bool,
}

impl Options {
    fn flags(self) -> u32 {
        u32::from(self.excerpts) | (u32::from(self.accessibility) << 1)
    }
}

impl Session {
    pub fn new() -> Result<Self, &'static str> {
        if unsafe { epublint_abi_version() } != 1 {
            return Err("unsupported EPUBLint ABI");
        }
        NonNull::new(unsafe { epublint_session_new() })
            .map(|p| Self(p, 0))
            .ok_or("could not create validation session")
    }

    /// Drop all stored summaries when the editor closes a project.
    pub fn reset(&mut self) {
        unsafe { epublint_session_reset(self.0.as_ptr()) }
    }

    /// Include local file dependencies in subsequent JSON reports.
    pub fn collect_dependencies(&mut self, enabled: bool) {
        self.1 = if enabled { 4 } else { 0 };
    }

    /// Validate an unpacked directory. Check the finished EPUB separately.
    pub fn directory(&mut self, path: &str, options: Options) -> Result<Report, &'static str> {
        let path = CString::new(path).map_err(|_| "path contains NUL")?;
        let raw = unsafe {
            epublint_validate_directory(self.0.as_ptr(), path.as_ptr(), self.1 | options.flags())
        };
        NonNull::new(raw).map(Report).ok_or("validation failed")
    }

    /// Borrow the contents of the draft for this call. Only the UTF-8 names
    /// and the array of descriptors need conversion to C representations.
    pub fn resources(
        &mut self,
        entries: &[(&str, &[u8])],
        options: Options,
    ) -> Result<Report, &'static str> {
        let names = entries
            .iter()
            .map(|(name, _)| CString::new(*name))
            .collect::<Result<Vec<_>, _>>()
            .map_err(|_| "path contains NUL")?;
        let resources: Vec<_> = names
            .iter()
            .zip(entries)
            .map(|(name, (_, data))| Resource {
                path: name.as_ptr(),
                data: data.as_ptr(),
                size: data.len(),
            })
            .collect();
        let raw = unsafe {
            epublint_validate_resources(
                self.0.as_ptr(),
                resources.as_ptr(),
                resources.len(),
                self.1 | options.flags(),
            )
        };
        NonNull::new(raw).map(Report).ok_or("validation failed")
    }

    /// Read a UTF-8 path synchronously.
    pub fn file(&mut self, path: &str) -> Result<Report, &'static str> {
        self.file_with(path, Options::default())
    }

    pub fn file_with(&mut self, path: &str, options: Options) -> Result<Report, &'static str> {
        let path = CString::new(path).map_err(|_| "path contains NUL")?;
        let raw = unsafe {
            epublint_validate_file_ex(self.0.as_ptr(), path.as_ptr(), self.1 | options.flags())
        };
        NonNull::new(raw).map(Report).ok_or("validation failed")
    }

    /// Validate an already serialized EPUB. No temporary file is required.
    pub fn bytes(&mut self, book: &[u8]) -> Result<Report, &'static str> {
        self.bytes_with(book, Options::default())
    }

    pub fn bytes_with(&mut self, book: &[u8], options: Options) -> Result<Report, &'static str> {
        let raw = unsafe {
            epublint_validate_bytes_ex(
                self.0.as_ptr(),
                book.as_ptr(),
                book.len(),
                self.1 | options.flags(),
            )
        };
        NonNull::new(raw).map(Report).ok_or("validation failed")
    }
}

impl Report {
    pub fn cache_hits(&self) -> u32 {
        unsafe { epublint_cache_hits(self.0.as_ptr()) }
    }

    /// 0 for no errors, 1 for validation errors, 2 for a tool or I/O error.
    pub fn status(&self) -> i32 {
        unsafe { epublint_status(self.0.as_ptr()) }
    }

    /// Whether all selected checks finished, even if they found errors. Requires EPUBLint 0.9 or later.
    pub fn complete(&self) -> bool {
        unsafe { epublint_complete(self.0.as_ptr()) != 0 }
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
