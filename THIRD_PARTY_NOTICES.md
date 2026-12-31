# Third-Party Notices

FeatherSFTPd is copyright (c) 2027, H. Zhan, https://github.com/zhxai/FeatherSFTPd, and is licensed under the GNU General Public License v3 (GPL-3.0). The full text is in `LICENSE`.

This file summarizes the third-party components used by FeatherSFTPd and where their full license texts are kept. The same notices and license files are included with the Windows binary distribution.

## FLTK

- **Used for:** GUI toolkit; the Windows build dynamically links `libfltk-1.4.dll` (FLTK 1.4.5).
- **License:** GNU Library General Public License (LGPL) v2 with the FLTK exceptions.
- **Copyright:** Copyright 1998-2026 by Bill Spitzak and others.
- **Attribution:** FeatherSFTPd is based in part on the work of the FLTK project (https://www.fltk.org).
- **Full license text:** `licenses/FLTK-COPYING`.

## libssh

- **Used for:** SSH transport and cryptography setup; the Windows build dynamically links `libssh.dll` (libssh 0.12.2). The SFTP v3 protocol and Windows filesystem sandbox are implemented by FeatherSFTPd.
- **License:** GNU Lesser General Public License (LGPL) v2.1.
- **Copyright:** Copyright by the libssh authors and contributors, including Aris Adamantiadis and Andreas Schneider.
- **Full license text:** `licenses/libssh-COPYING`.

## OpenSSL

- **Used for:** Cryptographic primitives used by libssh; the Windows build dynamically links `libcrypto-4-x64.dll` (OpenSSL 4.1.1).
- **License:** Apache License 2.0.
- **Copyright:** Copyright by the OpenSSL Project.
- **Attribution:** This product includes software developed by the OpenSSL Project for use in the OpenSSL Toolkit (https://www.openssl.org/).
- **Full license text:** `licenses/OpenSSL-LICENSE`.

## zlib

- **Used for:** Deflate compression used by FLTK and libssh; the Windows build dynamically links `libz-1.dll` (zlib 1.4).
- **License:** zlib License.
- **Copyright:** Copyright (C) 1995-2026 Jean-loup Gailly and Mark Adler.
- **Full license text:** `licenses/zlib-LICENSE`.

## GCC runtime libraries and winpthreads

These libraries are bundled with the Windows binary distribution:

- `libgcc_s_seh-1.dll` and `libstdc++-6.dll`: GNU GPL v3 or later with the GCC Runtime Library Exception 3.1. Copyright Free Software Foundation, Inc. Full GPLv3 text: `LICENSE`; runtime exception text: `licenses/GCC-RUNTIME-COPYING.RUNTIME`.
- `libwinpthread-1.dll`: permissive license (MIT-style terms with BSD-licensed parts derived from Lockless Inc.). Copyright mingw-w64 project and Lockless Inc. Full license text: `licenses/WinPthreads-COPYING`.
