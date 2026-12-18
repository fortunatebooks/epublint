# EPUBLint

Right-click a local EPUB file in the Explorer and choose **EPUBLint: Check EPUB**.
Or open the Command Palette, type **EPUBLint** and choose a book. The second
command adds accessibility checks, including questions for a human reviewer.

The Output panel shows the result, locations in the EPUB and suggestions.
The extension checks the saved book, runs entirely on this computer and
never uploads or modifies a file. It includes its own WebAssembly validator.
No Java, Node installation or command-line setup is required.

This extension checks one local EPUB of up to 256 MiB at a time.
For larger books, remote paths or batches, see the
[native downloads](https://github.com/fortunatebooks/epublint/releases).
A clean report only covers the rules implemented by EPUBLint.
