FeatherSFTPd
============

`English <README.rst>`_ | 简体中文

.. image:: FeatherSFTPd.png
   :alt: FeatherSFTPd 主界面
   :align: center

设计目标
--------

FeatherSFTPd 是一个极简的临时 SFTP 服务器，带有小巧的原生图形界面，面向家庭局域网、办公室和实验室中偶尔需要临时进行大量文件、数据和代码传输的场景。这类场景通常不需要搭建完整的 SSH 服务器。

软件为绿色便携形式：配置文件、服务器主机密钥和语言文件都存放在可执行文件所在目录，不写注册表，也不使用 AppData。启动服务器、把界面显示的局域网地址和凭据告知另一台设备、传输文件，然后停止服务器或直接关闭窗口即可。

功能
----

* **绿色便携**：``feathersftpd.ini``、Ed25519 主机密钥以及 ``data/lang/*.ini`` 均位于程序所在目录。
* **自动显示局域网地址**：显示当前局域网 IPv4 地址，可手动刷新。服务器监听 TCP 2222 端口。
* **九种界面语言**：默认英文，另提供西班牙语、葡萄牙语、意大利语、法语、俄语、德语、瑞典语和简体中文。切换后立即生效并保存到 INI。
* **临时用户（默认）**：用户名默认为 ``sftp_user``，可自行修改；每次启动随机生成 10 位字母数字密码，也可点击重新生成。临时凭据不会写入磁盘。
* **已保存用户**：可将一组或多组用户名/密码保存到 INI（明文存储，界面有明确警告），通过下拉框选择已保存用户，并在管理对话框中删除。临时用户模式下的 **保存用户** 按钮会把当前用户名和密码加入已保存用户列表。
* **根目录选择**：可以临时指定根目录，也可以勾选 **在 INI 中记住根目录**。最多记忆 8 个目录，通过 **已记忆...** 菜单选择，并可在管理对话框中删除。
* **服务器控制与日志**：启动/停止按钮、运行状态、提示信息，以及带自动滚动条和自动滚底的实时日志区域。关闭窗口会自动停止服务器、保存配置并退出。
* **Ed25519 主机密钥**：首次启动时在程序目录生成，之后复用。若已有密钥文件损坏，启动会失败而不会悄悄覆盖。
* **基于 SSH 的 SFTP**：仅接受密码认证（常量时间比较），仅允许 ``sftp`` 子系统。自带的 SFTP v3 实现支持 open/read/write/close、stat/lstat/fstat、setstat/fsetstat、opendir/readdir、mkdir/rmdir、remove、rename（含 ``posix-rename@openssh.com``）、realpath 和 ``statvfs@openssh.com``；不支持并拒绝符号链接。
* **根目录沙箱**：所有 SFTP 路径都映射到配置的根目录内部；拒绝盘符/UNC 形式路径、NTFS 备用数据流、Windows 保留设备名、尾部点或空格以及重解析点（符号链接和目录联接），``..`` 也不能越出根目录。

使用方法
--------

1. 解压便携目录并运行 ``FeatherSFTPd.exe``。
2. 查看界面显示的 **局域网 IP** 和端口（2222）。切换网络后可点击 **刷新**。
3. 选择 **临时用户** 或 **已保存用户**：
   * **临时用户**：可修改用户名（默认 ``sftp_user``）和随机生成的密码，或点击 **重新生成**。点击 **保存用户** 可将当前凭据保存为已保存用户。
   * **已保存用户**：从下拉框选择已保存用户，密码以只读方式显示。已保存凭据会以明文写入 INI。
4. 通过 **浏览...** 选择根目录，或从 **已记忆...** 选择以前的目录。如需把当前目录保存到 INI，勾选 **在 INI 中记住根目录**。
5. 点击 **启动服务器**。如果 Windows 防火墙弹出提示，请允许 FeatherSFTPd 在专用网络中通信。
6. 在另一台设备上使用任意 SFTP 客户端（WinSCP、FileZilla、OpenSSH ``sftp`` 等），连接界面显示的 IP 和 2222 端口，并使用所选用户名和密码，例如：

   .. code-block:: sh

      sftp -P 2222 sftp_user@192.168.1.10

7. 传输完毕后点击 **停止服务器**。点击窗口关闭按钮同样会自动停止服务器并正常退出。

如果 2222 端口已被占用或根目录无效，启动会失败，原因会显示在服务器日志和状态提示中。

配置与文件
----------

所有文件都在 ``FeatherSFTPd.exe`` 所在目录中查找，不使用 AppData。

``feathersftpd.ini``
   INI 配置文件，包含 ``[general]``、``[credentials]`` 和 ``[server]`` 三个区段。

   .. code-block:: ini

      [general]
      language=zh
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

   * ``save_credentials`` 记录启动时是否选中了 **已保存用户** 模式（并不表示要把临时凭据写入磁盘）。
   * 处于已保存用户模式时，``username``/``password`` 写入当前选择的已保存用户；临时用户模式下为空。
   * ``saved_username_N``/``saved_password_N`` 保存已保存用户列表，即使当前处于临时用户模式也会保留。
   * 仅在 ``save_directory=true`` 时写入 ``directory``；``remembered_directories`` 独立保留。
   * 旧版本只保存单个 ``username``/``password`` 的 INI 会被读取为一条已保存用户。

``feathersftpd_host_ed25519_key``
   服务器 Ed25519 主机密钥。首次启动生成，之后复用。删除后下次启动会重新生成，客户端会看到不同的主机密钥。

``data/lang/*.ini``
   九种界面语言的 UTF-8 翻译文件。文件缺失或无效时会回退到英文。

安全说明
--------

* 客户端与服务器之间的传输由 SSH 加密，但本程序定位为临时局域网服务。请在可信网络中使用，不要把 2222 端口暴露到公网。
* 仅支持密码认证，且仅允许 SFTP 子系统；FeatherSFTPd 不是通用 SSH 服务器。
* **已保存用户以明文保存在 ``feathersftpd.ini`` 中**。如果不希望凭据落盘，请使用临时用户模式；不再需要的已保存用户可在管理对话框中删除。
* 临时密码在启动时生成，由 10 位字母和数字组成，便于在另一台设备上输入；它属于便利性临时凭据，不是高强度的长期密钥。
* 服务器以当前 Windows 账户的正常权限运行。已认证的 SFTP 客户端可以访问根目录内的文件，请谨慎选择根目录。虚拟文件系统会阻止越出根目录，并拒绝重解析点。
* 主机密钥未加密保存在程序目录。能替换该文件的人可以冒充服务器欺骗首次连接的客户端。
* 停止服务器或关闭窗口时，活动连接会被及时关闭。

在 Windows 上从源码构建
-----------------------

以下为在 Windows 上编译 FeatherSFTPd 的方法。

环境要求：

* Windows 10/11 x64
* MSYS2 UCRT64 工具链，包含支持 C++20 的 GCC、CMake 3.20+ 和 Ninja
* MSYS2 UCRT64 软件包：FLTK 1.4 和启用服务端支持的 libssh 0.12

在 MSYS2 UCRT64 终端中安装依赖：

.. code-block:: sh

   pacman -S --needed mingw-w64-ucrt-x86_64-gcc \
     mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja \
     mingw-w64-ucrt-x86_64-fltk mingw-w64-ucrt-x86_64-libssh

配置并编译：

.. code-block:: sh

   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DFS_BUILD_TESTS=ON
   cmake --build build

CMake 默认 ``FS_UCRT_ROOT`` 为 ``C:/msys2/ucrt64``；如果 MSYS2 安装在其他位置，可传入 ``-DFS_UCRT_ROOT=<路径>``。编译会生成 ``build/FeatherSFTPd.exe``，并自动把 ``data/lang`` 复制到程序旁边。

运行测试：

.. code-block:: sh

   ./build/test_core.exe data/lang
   ./build/test_sftp_integration.exe

单元测试覆盖配置、翻译、路径规范化、文件系统沙箱、主机密钥和密码生成。集成测试使用真实的 libssh 客户端验证密码认证、SFTP 传输（含 Unicode 文件名和 150 KB 上传/下载往返）、目录与重命名操作、根目录约束，以及存在活动连接时的停止流程。

版权与许可
----------

FeatherSFTPd 版权归 (c) 2027, H. Zhan, https://github.com/zhxai/FeatherSFTPd 所有，采用 GNU General Public License v3（GPL-3.0）许可。完整许可证文本见 ``LICENSE``。

FeatherSFTPd 使用了以下第三方组件：

* **FLTK** 1.4.5 — GUI 工具包；版权 1998-2026 归 Bill Spitzak 及其他贡献者所有，采用 LGPL v2 with FLTK exceptions 许可。FeatherSFTPd is based in part on the work of the FLTK project (https://www.fltk.org)。
* **libssh** 0.12.2 — SSH 传输；版权归 libssh 作者及贡献者（包括 Aris Adamantiadis 和 Andreas Schneider）所有，采用 LGPL v2.1 许可。
* **OpenSSL** 4.1.1 — libssh 使用的密码学库；版权归 OpenSSL Project 所有，采用 Apache-2.0 许可。
* **zlib** 1.4 — FLTK 和 libssh 使用的压缩库；版权 (C) 1995-2026 归 Jean-loup Gailly 和 Mark Adler 所有，采用 zlib 许可。
* **GCC 运行时库与 winpthreads** — 随 Windows 二进制分发：``libgcc_s_seh-1.dll`` 和 ``libstdc++-6.dll``（GPL v3 或更高版本，附 GCC Runtime Library Exception 3.1），以及 ``libwinpthread-1.dll``（宽松的 MIT 风格许可）；版权归 Free Software Foundation, Inc. 和 mingw-w64 项目所有。

完整第三方声明与许可证全文见 ``THIRD_PARTY_NOTICES.md`` 和 ``licenses/`` 目录。

开发
----

FeatherSFTPd 使用 DeepSeek-V4.1-Flash-1214 开发。
