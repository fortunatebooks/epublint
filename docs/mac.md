# Checking a book on a Mac

[Download the Mac app](https://github.com/fortunatebooks/epublint/releases/latest/download/epublint-macos-app.zip).
Double-click the ZIP, drag EPUBLint to Applications and open it. The same
download runs on Apple silicon and Intel Macs with macOS 13 or later.

Drop one EPUB anywhere in the window. You can also choose **Open EPUB** in
the File menu or use **Open With** in Finder. The book stays on your Mac.

Tick **Include accessibility checks** before you open the book if you want
a second set of checks. Some questions, such as whether a picture needs a
longer description, take a human reader to answer.

<img src="mac-findings.png" width="500" alt="Invalid EPUB. A link points to strat. EPUBLint suggests start and lists the source file, line and column.">

In this example the table of contents links to a section called `strat`.
There's a section called `start`. Look at line 3 of `EPUB/nav.xhtml`
and check which one the author meant. EPUBLint never changes the book.

**Copy report** puts the findings on the clipboard. **Save report** writes
a text file. The File menu also has **Save JSON** for developers. Reports
can include filenames and details of your book. Read them before sharing.

A green check means the book passed the rules in this version of EPUBLint.
[See the limits of those checks](../README.md#measured-results). If checking
stops early, the window says so. Choose **Check another** to start over,
or drop the next book directly onto the report.

## Inside the app

The window uses AppKit and links the same native library as the command
line tool. It calls the C API on a background queue. There's no server,
embedded browser, helper process or account. Books with no findings skip
setting up the report viewer. A short check usually finishes before the
progress indicator has to appear.

To build it on macOS 13 or later with Xcode and CMake installed, run these
commands at the root of the source tree.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DEPUBLINT_BUILD_MAC_APP=ON -DEPUBLINT_LTO=ON
cmake --build build --target epublint_app epublint_app_test
ctest --test-dir build --output-on-failure -R '^mac_app$'
open build/apps/macos/EPUBLint.app
```

The test uses a private drag pasteboard and generated books. To measure the
overhead on your Mac, run the following command. It alternates 51 checks of
a generated 100-chapter book in the same process. Both paths open the EPUB
from disk, with no cached session. Window timings include dispatch and layout.
They exclude application launch, drawing to the display and file selection.
The memory readings cover the entire AppKit test process, including both paths.

```sh
EPUBLINT_MAC_BENCH=1 python3 tests/mac_app.py build/apps/macos/epublint_app_test web/books.svg
```
