# Third-party notices

`LICENSE` covers Alien Studio's own source code. The material below comes from other projects
and is distributed under its own terms.

## Starter Pack (`content/Starter Pack`)

Samples and MIDI clips copied next to the executable as `Starter Pack`. Every file is
listed with its source, license and original in `content/Starter Pack/manifest.csv`, and
the full license texts are in `content/Starter Pack/LICENSES`. The EDM and pop samples and
clips (source `alien` in the manifest) are the project's own, released as CC0 1.0.

| Source | Used for | License |
| --- | --- | --- |
| Virtuosity Drums, Versilian Studios and Karoryfer Samples (<https://github.com/sfzinstruments/virtuosity_drums>) | Drum kit and percussion one-shots | CC0 1.0 |
| Versilian Community Sample Library, Versilian Studios (<https://github.com/sgossner/VCSL>) | Claps | CC0 1.0 |
| free-midi-chords, Copyright (c) 2019 Ludovic Drolez (<https://github.com/ldrolez/free-midi-chords>) | Chord progression MIDI clips | MIT |
| Groove MIDI Dataset, Google LLC (<https://magenta.tensorflow.org/datasets/groove>) | Drum groove MIDI clips, shortened to four bars | CC BY 4.0 |

## ARA SDK

Alien Studio hosts ARA 2 plug-ins using the ARA SDK 2.3 by Celemony Software GmbH
(<https://github.com/Celemony/ARA_SDK>), licensed under the Apache License 2.0
(<https://www.apache.org/licenses/LICENSE-2.0>). It is fetched at build time and not
modified. ARA is a trademark of Celemony Software GmbH. The test build also fetches
Steinberg's VST3 SDK (MIT) to build the ARA SDK's test plug-in, which is not distributed.

## CLAP

Alien Studio hosts CLAP plug-ins using the CLAP 1.2.7 headers (<https://github.com/free-audio/clap>),
fetched at configure time and not modified.

```text
MIT License

Copyright (c) 2021 Alexandre BIQUE

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## JUCE

Alien Studio is built with JUCE 9 (<https://juce.com>), used under the GNU Affero General
Public License version 3 (<https://www.gnu.org/licenses/agpl-3.0.html>), one of the two
licences JUCE is offered under.
The third-party code that JUCE itself contains, with its versions and licences, is listed in the `JUCE.spdx.json` file of the JUCE source.

### QuickJS and CHOC

The Script Console's JavaScript engine is QuickJS, compiled from the copy inside JUCE's `juce_javascript` module (`choc/javascript/choc_javascript_QuickJS.h`).

- QuickJS: Copyright (c) 2017-2021 Fabrice Bellard and Charlie Gordon, MIT License. The licence text is in that header.
- CHOC: Copyright (c) 2022 Tracktion Corporation, ISC License (`choc/LICENSE.md` in the module).

## Steinberg ASIO SDK (Windows)

The ASIO Compatible logo (`assets/branding/ASIO-compatible-logo-Steinberg-TM-BW.png`) is Steinberg's trademark
artwork from the ASIO SDK 2.3.5, used unaltered under the Steinberg ASIO Usage Guidelines. The GNU GPL does not
cover it, and copies of this project may use it only as those guidelines allow.

Windows builds include ASIO support, built from the ASIO SDK 2.3 headers by Steinberg
Media Technologies GmbH that JUCE contains. The SDK is used under its GNU GPL version 3
option (<https://github.com/audiosdk/asio>). Use of the ASIO name and logo follows
Steinberg's ASIO usage guidelines, not the GPL.

ASIO is a registered trademark of Steinberg Media Technologies GmbH.

## Windows MIDI Services (`Windows.Devices.Midi2`, preview)

Windows builds ship `Windows.Devices.Midi2.dll` and `.pri` from Microsoft's preview package 0.99.107-preview.15
(<https://github.com/microsoft/MIDI/releases/tag/inbox-preview-15>) for MIDI 2.0 on Windows 11 25H2 and later.
These are preview APIs, not yet part of Windows, and may change. See `docs/MIDI2_WINDOWS.md`. MIT licence:

```text
Copyright (c) Microsoft Corporation.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## Ableton Link

Ableton Link 4.1.1 is fetched at configure time for network tempo, beat-phase and
transport synchronization (<https://github.com/Ableton/link>). Link is licensed
under GNU GPL version 2 or later. Its bundled standalone Asio submodule is
licensed separately; see the fetched source tree for its license terms.

## Signalsmith Stretch and Signalsmith Linear (`third_party/signalsmith-stretch`)

Header-only time-stretch and pitch-shift library, Copyright (c) 2022 Geraint Luff / Signalsmith Audio Ltd.
(<https://github.com/Signalsmith-Audio/signalsmith-stretch>, version 1.3.2, commit 88061fd), and the Signalsmith
Linear FFT library it uses, Copyright (c) 2025 Signalsmith Audio (<https://github.com/Signalsmith-Audio/linear>,
commit 7bb1c8f). Both are MIT licensed; the license texts are beside the code. Used by Live Stretch
and by the optional `ALIEN_WARP_ENGINE=signalsmith` warp engine (prototype).

## REX / REX2 (not bundled)

Alien Studio imports REX1 (`.rex`) as AIFF PCM and an open uncompressed REX2 fixture subset. Commercial
REX2 files that use Propellerhead/Reason Studios' proprietary lossless codec require the separate
**REX Shared Library**, which is **not** included in this repository or in Alien Studio builds. See
`docs/AUDIO_REX.md`. REX technology and the REX Shared Library are trademarks/products of Reason Studios.

## ONNX Runtime (x64 Windows builds)

Stem separation runs on ONNX Runtime 1.24.4, Copyright (c) Microsoft Corporation, MIT License
(<https://github.com/microsoft/onnxruntime>). Its `onnxruntime.dll` and `onnxruntime_providers_shared.dll` are
shipped beside the app with `ONNXRuntime-LICENSE.txt` and `ONNXRuntime-ThirdPartyNotices.txt`. They are fetched from
nuget.org at configure time and are not in this repository. The graphics-card path uses the DirectML that comes with
Windows; none is shipped. `-DALIEN_ENABLE_ONNX_STEM_SEPARATION=OFF` builds without any of this.

## Stem Fission model (downloaded on request, not bundled)

The app does not ship model weights. When the user agrees, it downloads the v1-Small model from
<https://huggingface.co/johannhartmann/stem-fission-onnx> at a fixed revision and checks the size and SHA-256 of
every file.

The model is Stem Fission by Meta (<https://github.com/facebookresearch/stem-fission>), code and weights under the
MIT License, Copyright (c) Meta Platforms, Inc. and affiliates. The weights of its audio encoder are derived from
PupuM2D (<https://github.com/sizigi/PupuM2D>) and are also covered by its MIT License, Copyright (c) 2026 PupuM2D
contributors. The 16-bit ONNX conversion is by johannhartmann, under the same licences. The app's processing around
the model follows Meta's reference code (MIT), and its resampler follows torchaudio's (BSD 2-Clause).

> R. Dunn, L. Polisi, Z. Qian, J. Cheng and G.-P. Yang, "Stem Fission: Source Separation Using Pre-learned
> Embeddings", arXiv:2612.27694, 2026.

Both MIT notices:

> Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
> documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
> rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
> permit persons to whom the Software is furnished to do so, subject to the following conditions:
>
> The above copyright notice and this permission notice shall be included in all copies or substantial portions of
> the Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO
> THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
> AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF
> CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
> IN THE SOFTWARE.
