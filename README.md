# StreamMix for OBS

OBS Studio plugin that sends the audio tracks chosen by the streamer to StreamMix, so that each viewer can set the volume of the voice, the game or the music. The stream sent to Twitch is never modified.

## Install

Download `StreamMix-Setup.exe` from the [Releases](https://github.com/StreamMIX/streammix-obs/releases).

Windows x64 only. Close OBS, run `StreamMix-Setup.exe`, open OBS, then go to **Tools > StreamMix** to paste your key and choose your tracks.

## Build

Visual Studio 2022 and CMake 3.28 or later are required. The other dependencies are downloaded by CMake.

```bash
cmake --preset windows-x64 -DSTREAMMIX_SERVER_URL=https://streammix.tv
cmake --build --preset windows-x64
ctest --preset windows-x64
```

The installer is created in `build_x64/installer` if [Inno Setup](https://jrsoftware.org/isinfo.php) is installed.

## License

[GPL version 2](LICENSE). Based on [obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate). Uses [Opus](https://opus-codec.org), under a BSD license.
