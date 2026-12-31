FeatherSFTPd
============

English | `简体中文 <README_cn.rst>`_

.. image:: FeatherSFTPd.png
   :alt: FeatherSFTPd main window
   :align: center

Design goals
------------

FeatherSFTPd is a minimalist temporary SFTP server with a small native GUI for home LANs, offices, and labs. It is intended for occasional bulk file, data, and source transfers where setting up a full SSH server would be overkill.

The program is portable ("green"): the configuration file, server host key, and language files live next to the executable, with no registry entries and no data in AppData. Start the server, share the displayed LAN address and credentials with the other device, transfer the files, then stop the server or simply close the window.

Features
--------

* **Portable and self-contained** — ``feathersftpd.ini``, the Ed25519 host key, and ``data/lang/*.ini`` are kept in the executable's folder.
* **LAN address display** — shows the current LAN IPv4 address(es) and refreshes on demand. The server listens on TCP port 2222.
* **Nine UI languages** — English by default, plus Spanish, Portuguese, Italian, French, Russian, German, Swedish, and Simplified Chinese. Switching language takes effect immediately and is saved to the INI file.
* **Temporary user (default)** — username defaults to ``sftp_user`` and is editable; a new random 10-character letter-and-digit password is generated at each launch and can be regenerated. Temporary credentials are never written to disk.
* **Saved users** — save one or more username/password pairs to the INI file (stored in plain text, with a clear warning in the UI), choose a saved user from a drop-down list, and delete saved users from the Manage dialog. The **Save user** button in Temporary user mode adds the current credentials to the saved-user list.
* **Flexible root directory** — set a directory temporarily, or tick **Remember root directory in INI**. Up to 8 remembered directories are kept in a list and can be picked from the **Remembered...** menu; the Manage dialog can delete remembered directories.
* **Server control and log** — Start/Stop buttons, a running indicator, a status message, and a live log pane with an automatic scrollbar and auto-scroll. Closing the window stops the server, saves the configuration, and exits.
* **Ed25519 host key** — generated in the executable's folder on first start and reused afterwards. A damaged existing key file causes startup to fail instead of being silently overwritten.
* **SFTP over SSH** — password authentication only (constant-time comparison); the server accepts only the ``sftp`` subsystem. The SFTP v3 implementation supports open/read/write/close, stat/lstat/fstat, setstat/fsetstat, opendir/readdir, mkdir/rmdir, remove, rename (including ``posix-rename@openssh.com``), realpath, and ``statvfs@openssh.com``. Symbolic links are not supported and are rejected.
* **Root-directory sandbox** — all SFTP paths are mapped inside the configured root directory. Drive-qualified/UNC-style paths, alternate data streams, reserved DOS device names, trailing dots or spaces, and reparse points (symbolic links and junctions) are rejected, and ``..`` components cannot escape the root.

Usage
-----

1. Extract the portable folder and run ``FeatherSFTPd.exe``.
2. Check the displayed **LAN IP** and port (2222). Click **Refresh** after changing networks.
3. Choose **Temporary user** or **Saved user**:
   * For **Temporary user**, edit the username (default ``sftp_user``) or the generated password, or click **Regenerate**. Click **Save user** to store the current credentials as a saved user.
   * For **Saved user**, pick a saved user from the drop-down list. The password is shown read-only. Saved credentials are stored in plain text in the INI file.
4. Choose the root directory with **Browse...**, or pick one from **Remembered...**. Tick **Remember root directory in INI** if the directory should be saved as the current directory.
5. Click **Start Server**. If Windows Firewall prompts, allow FeatherSFTPd on private networks.
6. From the other device, connect with any SFTP client (WinSCP, FileZilla, OpenSSH ``sftp``, etc.) to the displayed IP on port 2222 using the chosen username and password, for example:

   .. code-block:: sh

      sftp -P 2222 sftp_user@192.168.1.10

7. Click **Stop Server** when finished. Clicking the window close button also stops the server and exits cleanly.

If port 2222 is already in use or the root directory is invalid, startup fails and the reason is shown in the server log and status message.

Configuration and files
-----------------------

All files are looked up in the folder that contains ``FeatherSFTPd.exe``, not in AppData.

``feathersftpd.ini``
   INI configuration with three sections: ``[general]``, ``[credentials]``, and ``[server]``.

   .. code-block:: ini

      [general]
      language=en
      save_credentials=true
      save_directory=true

      [credentials]
      ; WARNING: saved usernames and passwords are stored in plain text.
      selected_user=alice
      username=alice
      password=secret123
      saved_username_1=alice
      saved_password_1=secret123

      [server]
      directory=C:\Share
      remembered_directories=C:\Share|D:\Transfer

   * ``save_credentials`` records whether **Saved user** mode was selected (not whether temporary credentials should be saved).
   * ``username``/``password`` hold the selected saved user when Saved user mode is active and are empty in Temporary user mode.
   * ``saved_username_N``/``saved_password_N`` store the saved-user list, which persists even while Temporary user mode is active.
   * ``directory`` is written only when ``save_directory=true``; ``remembered_directories`` persists independently.
   * INI files from earlier versions that stored a single ``username``/``password`` pair are read as one saved user.

``feathersftpd_host_ed25519_key``
   The server's Ed25519 host key. It is created on first start and reused on later starts. Deleting it causes a new key to be generated; clients will then see a different host key.

``data/lang/*.ini``
   UTF-8 translation files for the nine UI languages. Missing or invalid language files fall back to English.

Security notes
--------------

* Traffic between client and server is protected by SSH, but this is a temporary LAN service. Use it on trusted networks and do not expose port 2222 to the public internet.
* Password authentication is the only accepted authentication method, and only the SFTP subsystem is allowed. FeatherSFTPd is not a general-purpose SSH server.
* **Saved users are stored in plain text** in ``feathersftpd.ini``. Use Temporary user mode if you do not want credentials written to disk, or delete saved users from the Manage dialog when they are no longer needed.
* The temporary password is generated at startup from letters and digits (10 characters) for easy typing on another device; it is a convenience credential, not a high-entropy long-term secret.
* The server runs with the Windows account's normal permissions. Files inside the configured root directory are accessible to the authenticated SFTP client, so choose the root directory carefully. The virtual filesystem prevents escaping that root directory and refuses reparse points.
* The host key file is stored unencrypted next to the executable. Anyone who can replace it can impersonate the server to clients connecting for the first time.
* When the server is stopped or the window is closed, active connections are closed promptly.

Building from source on Windows
-------------------------------

The following describes how to build FeatherSFTPd on Windows.

Requirements:

* Windows 10 or 11 x64
* MSYS2 UCRT64 toolchain with GCC supporting C++20, CMake 3.20+, and Ninja
* MSYS2 UCRT64 packages: FLTK 1.4 and libssh 0.12 (with server support enabled)

Install dependencies in an MSYS2 UCRT64 shell:

.. code-block:: sh

   pacman -S --needed mingw-w64-ucrt-x86_64-gcc \
     mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja \
     mingw-w64-ucrt-x86_64-fltk mingw-w64-ucrt-x86_64-libssh

Configure and build:

.. code-block:: sh

   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DFS_BUILD_TESTS=ON
   cmake --build build

CMake defaults ``FS_UCRT_ROOT`` to ``C:/msys2/ucrt64``; pass ``-DFS_UCRT_ROOT=<path>`` if MSYS2 is installed elsewhere. The build produces ``build/FeatherSFTPd.exe`` and copies ``data/lang`` next to it automatically.

Run the tests:

.. code-block:: sh

   ./build/test_core.exe data/lang
   ./build/test_sftp_integration.exe

The unit tests cover configuration, translations, path normalization, filesystem sandboxing, host key handling, and password generation. The integration test uses a real libssh client to verify password authentication, SFTP transfers (including Unicode names and a 150 KB upload/download round trip), directory and rename operations, root-directory confinement, and shutdown with an active client.

Copyright and licenses
----------------------

FeatherSFTPd is copyright (c) 2027, H. Zhan, https://github.com/zhxai/FeatherSFTPd, and is licensed under the GNU General Public License v3 (GPL-3.0). See ``LICENSE`` for the full license text.

FeatherSFTPd uses the following third-party components:

* **FLTK** 1.4.5 — GUI toolkit; copyright 1998-2026 by Bill Spitzak and others, licensed under LGPL v2 with the FLTK exceptions. FeatherSFTPd is based in part on the work of the FLTK project (https://www.fltk.org).
* **libssh** 0.12.2 — SSH transport; copyright by the libssh authors and contributors (including Aris Adamantiadis and Andreas Schneider), licensed under LGPL v2.1.
* **OpenSSL** 4.1.1 — cryptography library used by libssh; copyright by the OpenSSL Project, licensed under Apache-2.0.
* **zlib** 1.4 — compression library used by FLTK and libssh; copyright (C) 1995-2026 Jean-loup Gailly and Mark Adler, licensed under the zlib license.
* **GCC runtime libraries and winpthreads** — bundled with the Windows binary: ``libgcc_s_seh-1.dll`` and ``libstdc++-6.dll`` (GPL v3 or later with the GCC Runtime Library Exception 3.1), and ``libwinpthread-1.dll`` (permissive MIT-style license); copyright by the Free Software Foundation, Inc. and the mingw-w64 project.

Full third-party notices and license texts are included in ``THIRD_PARTY_NOTICES.md`` and the ``licenses/`` directory.

Development
-----------

FeatherSFTPd was developed with DeepSeek-V4.1-Flash-1214.
