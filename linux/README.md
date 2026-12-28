# Linux viewer

The GTK4 viewer opens OS/2 INF and HLP books, Markdown, PDFs and DjVu scans. With no filename, it opens the bundled `README.inf` guide. Use **Open** or pass a
filename to `crxview`. Click a topic or link to read it and use **Back**
to return. Type in the sidebar to search the whole book. Press Enter to
open the first result and clear the search to restore the contents.

Use the header arrows or **Page Up** and **Page Down** to move between topics or pages.
The counter shows your position in the document. **Dark Mode** changes the GTK theme
and reverses lightness on PDF and DjVu pages for the current session.

## Reading Markdown

Open a UTF-8 `.md` or `.markdown` file with **Open** or run
`crxview README.md`. The shared cREXX reader splits the document at
headings. Use the sidebar to move between sections or search the document.
The viewer displays emphasis, code, quotes, lists, task boxes and tables.
Follow heading links and use **Back** to return within a document.

Relative images and Markdown links resolve inside the document directory.
Opening another file starts a new navigation history. HTTP and HTTPS links
open in your browser when clicked. The viewer does not fetch remote images
or interpret raw HTML.

## Reading PDF and DjVu pages

Use the sidebar or the up and down buttons to change pages. The viewer
fits pages to the window width. Use − and + to zoom from 50% to 300%.
Expand **Page text** or **Embedded OCR text** below the image to select
and copy text. Search uses the text already in the document.

The shared cREXX PDF reader provides text, page geometry and drawing
commands. GTK and Cairo render supported paths, JPEG and Group 4 scans,
and positioned text with substitute fonts. Complex layouts, mixed graphics
and unsupported font encodings can lose content. Expand **Page text** to
inspect extracted text. Encrypted PDFs are unsupported.

The shared cREXX DjVu reader supports single-page and
bundled documents. Some photographic layers are unavailable. The viewer
flags partial scans and shows embedded text if decoding fails.

## Ubuntu 24.04

Extract the Linux workflow artifact for your architecture. From the
directory containing the extracted package, run
`sudo apt install ./crxview_*.deb`. Launch crxview from the applications
menu or run `crxview filename.inf`. The package includes rxipfc, inf2ipf,
md2ipf and book2md.

## Build from the repository root

Use a native Linux terminal with Git. The commands below build the pinned
cREXX toolchain, compile the viewer and run the tests under Xvfb.

```sh
sudo apt-get update
xargs sudo apt-get install -y < linux/dependencies.txt
git init -q build/crexx
git -C build/crexx fetch --depth 1 https://github.com/rvjansen/CREXX.git "$(cat crexx/revision.txt)"
git -C build/crexx checkout --detach FETCH_HEAD
sh linux/build-crexx.sh build/crexx build/sdk
cmake -S . -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCREXX_BIN="$PWD/build/sdk/bin" -DCRXVIEW_VIEWER=ON
cmake --build build/linux --parallel 3
ctest --test-dir build/linux --output-on-failure
(cd build/linux && cpack)
```

With a graphical session, run `build/linux/bin/crxview` to read the bundled guide. The viewer requires GTK 4.10
or later. For a build without GTK, omit `-DCRXVIEW_VIEWER=ON`.
