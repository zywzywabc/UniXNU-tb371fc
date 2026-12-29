# macOS Media Userspace Bridges (`Tb371fcVenus` & `Tb371fcCamera`)

This directory contains the shared kernel↔userspace IOUserClient ABI (`tb371fc_media_abi.h`) and macOS userspace bridge scaffolds for:

- **`Tb371fcVenusVTShim.c`**: Connects to IOKit service `Tb371fcVenus` (`tb371fc-extra=2`) to query Iris2 HFI capabilities (H.264/HEVC/VP9 up to 4K) and submit bitstream buffers, falling back cleanly to VideoToolbox software decode when Venus HFI is inactive.
- **`Tb371fcCameraCMIOShim.c`**: Connects to IOKit service `Tb371fcCamera` (`tb371fc-extra=2`) for CoreMediaIO (`CMIOExtension`) camera provider integration (rear OV13B10 13 MP + front Hi-846 8 MP).

## Status & Next Steps on macOS Build Host
- ABI validation is host-tested via `package/MediaShimsTests.c`.
- Packaging as a signed macOS `CMIOExtension` / VideoToolbox decoder bundle requires building on macOS with Xcode and implementing the corresponding kernel `IOUserClient` subclasses inside `Tb371fcVenus.cpp` and `Tb371fcCamera.cpp` once live Venus HFI and CAMSS CSI streams are hardware-verified under `tb371fc-extra=2`.
