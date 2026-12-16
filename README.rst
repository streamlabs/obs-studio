OBS Studio <https://obsproject.com>
===================================

.. image:: https://github.com/obsproject/obs-studio/actions/workflows/push.yaml/badge.svg?branch=master
   :alt: OBS Studio Build Status - GitHub Actions
   :target: https://github.com/obsproject/obs-studio/actions/workflows/push.yaml?query=branch%3Amaster

.. image:: https://badges.crowdin.net/obs-studio/localized.svg
   :alt: OBS Studio Translation Project Progress
   :target: https://crowdin.com/project/obs-studio

.. image:: https://img.shields.io/discord/348973006581923840.svg?label=&logo=discord&logoColor=ffffff&color=7389D8&labelColor=6A7EC2
   :alt: OBS Studio Discord Server
   :target: https://obsproject.com/discord

What is OBS Studio?
-------------------

OBS Studio is software designed for capturing, compositing, encoding,
recording, and streaming video content, efficiently.

It's distributed under the GNU General Public License v2 (or any later
version) - see the accompanying COPYING file for more details.

Quick Links
-----------

- Website: https://obsproject.com

- Help/Documentation/Guides: https://github.com/obsproject/obs-studio/wiki

- Forums: https://obsproject.com/forum/

- Build Instructions: https://github.com/obsproject/obs-studio/wiki/Install-Instructions

- Developer/API Documentation: https://obsproject.com/docs

- Donating/backing/sponsoring: https://obsproject.com/contribute

- Bug Tracker: https://github.com/obsproject/obs-studio/issues

Windows x64 builds
------------------

Use Visual Studio 2026 with the MSVC v143 14.44 x64/x86 build tools, the
matching 14.44 ATL headers and Windows SDK 10.0.26100.0. The x64 preset
also selects v143 for the 32-bit capture helpers. If switching from v145,
move both ``build_x64`` and ``build_x86`` aside before configuring.

OBS builds the CEF wrapper from the bundled SDK. With Quick Sync enabled,
CMake also fetches the Intel oneVPL 2.14 dispatcher sources pinned by
``obs-deps`` and builds them with the same toolset. For an offline configure,
set ``FETCHCONTENT_SOURCE_DIR_LIBVPL`` to the extracted oneVPL source tree.

Native Tests
------------

Native tests run through CTest, with Catch2 v3.11.0 matching OSN.
The normal OBS build dependencies are required; CMake
downloads Catch2 on the first configure unless it is already cached.

Run the following commands from the repository root on Windows to configure,
build, and run all native tests:

.. code-block:: powershell

   cmake --preset windows-ci-x64
   cmake --build build_x64 --config RelWithDebInfo --target tests
   ctest --test-dir build_x64 -C RelWithDebInfo --output-on-failure --no-tests=error

On macOS:

.. code-block:: console

   cmake --preset macos-ci
   cmake --build build_macos --config RelWithDebInfo --target tests
   ctest --test-dir build_macos -C RelWithDebInfo --output-on-failure --no-tests=error

The ``windows-ci-x64`` and ``macos-ci`` presets enable ``BUILD_TESTING``.
It defaults to ``OFF`` for other presets; pass ``-DBUILD_TESTING=ON`` when
configuring to enable it explicitly. CTest does not build tests, so repeat
the build step after code changes. Test executables and Catch2 are excluded
from installed product packages.

See `test/libobs/README.md <test/libobs/README.md>`_ for details about the
suite and adding cases.

Contributing
------------

- If you would like to help fund or sponsor the project, you can do so
  via `Patreon <https://www.patreon.com/obsproject>`_, `OpenCollective
  <https://opencollective.com/obsproject>`_, or `PayPal
  <https://www.paypal.me/obsproject>`_.  See our `contribute page
  <https://obsproject.com/contribute>`_ for more information.

- If you wish to contribute code to the project, please make sure to
  read the coding and commit guidelines:
  https://github.com/obsproject/obs-studio/blob/master/CONTRIBUTING.md
  
- Code for the project follows the code style guidelines, located
  here: https://github.com/obsproject/obs-studio/blob/master/CODESTYLE.md

- Developer/API documentation can be found here:
  https://obsproject.com/docs

- If you wish to contribute translations, do not submit pull requests.
  Instead, please use Crowdin.  For more information read this page:
  https://obsproject.com/wiki/How-To-Contribute-Translations-For-OBS

- Contributors to OBS Studio and related repositories are expected to
  follow our Code of Conduct, which can be read here:
  https://github.com/obsproject/obs-studio/blob/master/COC.rst

- Other ways to contribute are by helping people out with support on
  our forums or in our community chat.  Please limit support to topics
  you fully understand -- bad advice is worse than no advice.  When it
  comes to something that you don't fully know or understand, please
  defer to the official help or official channels. 


SAST Tools
----------

`PVS-Studio <https://pvs-studio.com/pvs-studio/?utm_source=website&utm_medium=github&utm_campaign=open_source>`_ - static analyzer for C, C++, C#, and Java code.
