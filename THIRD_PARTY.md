# Third-party notices

Original application code is covered by the [custom license](LICENSE). Each component below retains its own license. Windows releases carry license texts in the licenses directory. Debian packages use system libraries unless a component is identified as bundled.

## Desktop runtime

The Windows build dynamically links Qt 6.9.2, copyright The Qt Company Ltd. and other contributors, under LGPL 3.0. The included LGPL 3.0 and GPL 3.0 texts describe your rights. You can replace the DLLs and plugins with ABI-compatible versions. The project can be rebuilt from the source tag with an alternative Qt installation. Debugging those changes through reverse engineering is permitted.

Obtain matching Qt sources without charge from the [Qt 6.9.2 archive](https://download.qt.io/archive/qt/6.9/6.9.2/submodules/). The release uses qtbase, qtsvg, qtimageformats and qttranslations. The official Qt MinGW packages supply the unmodified shared libraries. Attribution for bundled components is in licenses/Qt-attributions.txt. This software is based in part on the work of the Independent JPEG Group.

The Windows runtime includes GCC 16.2.0 libstdc++ and libgcc under GPL 3.0 with the GCC Runtime Library Exception and the MinGW-w64 14.0.0 winpthreads runtime. See [GCC sources](https://gcc.gnu.org/releases.html), [MinGW-w64 sources](https://www.mingw-w64.org/) and [WinLibs](https://winlibs.com/). Windows installers use [Inno Setup](https://jrsoftware.org/isinfo.php) and the Simplified Chinese messages maintained by Zhenghan Yang and contributors.

## Lyrics

AstraLyrics includes [Lucide icons](https://lucide.dev/license) with their original notices in lyrics/art/Lucide.txt. The silent sample and illustration are provided as an original demonstration. No Spotify client, music, private playlists, authenticated responses or copyrighted recordings are distributed. Spotify is a trademark of Spotify AB. The application is independent and is not endorsed by Spotify. Online providers retain their rights in their services and content.
