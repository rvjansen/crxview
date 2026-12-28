# IBM OS/2 manuals

Start with [IPF Programming Guide and Reference](ipfref.inf). Search the book for **IPF Tag Reference** to look up markup.

| IBM Toolkit book | Useful topics in this edition |
| --- | --- |
| [IPF Programming Guide and Reference](ipfref.inf) | 155 Starting the IPF Compiler, 161 Interpreting IPFC Error Messages, 171 IPF Tag Reference |
| Using Your Toolkit (`usetlkt.inf`, optional) | 121 IPF Sample Program, 235 IPFC, 240 IPFC Environment Variables |
| Presentation Manager Programming Guide and Reference, part 3 (`pm3.inf`, optional) | 1791 Help Manager Message Processing, 1792 Help Manager messages |

Open `doc/ipfref.inf` in crxview on any supported platform. On macOS,
run this command from the repository root.

```sh
open -a "$PWD/macos/build/crxview.app" "$PWD/doc/ipfref.inf"
```

The repository includes `ipfref.inf`. To add the two optional IBM books from
the OS/2 Toolkit on the VisualAge C++ 4.0 CD, run these commands from the
repository root, substituting the path to your ISO.

```sh
bsdtar -xkf /path/to/990127_1101.iso -C doc --strip-components 3 \
    vacpp/toolkit/book/usetlkt.inf vacpp/toolkit/book/pm3.inf
(cd doc && shasum -a 256 -c SHA256SUMS)
```

## March 1992 edition

IBM's [OS/2 2.0 Information Presentation Facility Guide and Reference][guide]
(March 1992, S10G-6262-00) is included as a [341-page scan](Information_Presentation_Facility_Guide_and_Reference_199203.pdf)
used by the PDF tests. The [OS/2 Museum PDF](https://www.os2museum.com/files/docs/os220tl/os2-2.0-ipf-1992.pdf)
is a smaller ClearScan version with reconstructed fonts. Both use OCR.

Open the [original BookManager edition](ED1RBA00.BOO) in crxview for searchable
text and internal links without OCR. The [March 1994 OS/2
Collection catalog](https://bitsavers.org/bits/IBM/Softcopy_Collection_CD/SK2T-2176-00_OS2_Collection_199403/SK2T-2176-00_OS2_Collection_199403.pdf#search=ED1RBA00)
lists the BookManager book as `ED1RBA00` under OS/2 2.0 Technical Library.
The Toolkit INF above is a later edition.

Run `make doc-pdf` from the repository root to fetch the Bitsavers copy
as `doc/S10G-6262-00.pdf`.

[guide]: https://www.bitsavers.org/pdf/ibm/pc/os2/OS2_2.x/IBM_OS2_2.0_Technical_Library_1992/S10G-6262-00_OS2_2.0_Information_Presentation_Facility_Guide_and_Reference_199203.pdf
