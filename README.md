# OsteoCore

OsteoCore is an early, non-clinical Windows desktop prototype built with Qt 6 and
Open CASCADE Technology (OCCT). The current prototype loads an STL surface, displays
it in an OCCT 3D view, overlays a manually entered line, and exports the loaded
surface as STEP.

The geometry layer can calculate all unique intersections between the finite
origin-to-endpoint segment and the loaded surface. The UI reports only the hit
count; it does not classify entry/exit points or infer a drilling plan.
The user can display a local patch around the first segment intersection with
a configurable radius in STL model coordinates (default `5.0`, not assumed to be
millimeters). Whole STL facets are retained
when their closest point is within that radius, so the patch boundary follows
the mesh facets rather than being clipped exactly to a sphere.

## Scope and limitations

- This prototype is not for diagnosis, treatment planning, surgical use, or patient care.
- DICOM/NIfTI input and image segmentation are not part of this STL-only build.
- The displayed line is a manually entered visual overlay, not an extracted or validated drilling vector.
- STL does not reliably encode physical units or a clinical coordinate frame.
- STEP export assumes millimeters only after explicit user confirmation. It exports the
  loaded surface; it does not design a drill guide, sleeve, or bone-contact geometry.
- No patient data is persisted or sent over a network.

## Dependencies

- Visual Studio 2022 Build Tools with the C++ workload and Windows SDK
- CMake 3.24 or newer
- Qt 6 Widgets built for MSVC 2022 x64
- The existing VTK-free OCCT 8.0.1 x64 binaries in `vcpkg_installed/x64-windows`

The downloaded official OCCT 8.0.2 standalone package is not used: its runtime
DLLs require additional third-party DLLs not included in that archive. The existing
OCCT 8.0.1 package has VTK disabled and supplies the runtime dependencies used here.
The Qt Online Installer requires a Qt account. Select Qt 6 Widgets for MSVC 2022
64-bit; Qt is not yet installed. Review the applicable Qt and OCCT license terms
before redistribution.

## Configure and build

In a Visual Studio Developer PowerShell, adjust the Qt path if needed:

```powershell
cmake -S . -B build `
  -DCMAKE_PREFIX_PATH="C:/Qt/6.10.3/msvc2022_64"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

To build and run only geometry tests before Qt is installed:

```powershell
cmake -S . -B build-tests -DOSTEOCORE_BUILD_APP=OFF -DBUILD_TESTING=ON
cmake --build build-tests --config Release
ctest --test-dir build-tests -C Release --output-on-failure
```

Only the OCCT runtime dependencies used by the application are copied next to the
executable. No OCCT-to-VTK bridge or VTK runtime is linked or copied.

## GitHub setup

The repository intentionally excludes `build/`, `dist/`, `installer/`,
`vcpkg_installed/`, certificates and local Qt/Visual-Studio paths. To build after
cloning:

1. Install Visual Studio 2022 Build Tools with C++ and Windows SDK support.
2. Install Qt 6.10.3 for MSVC 2022 x64 under a local Qt installation.
3. Restore OCCT 8.0.1 x64 binaries under `vcpkg_installed/x64-windows`.
4. Run `cmake --preset windows-msvc-release`.
5. Build with `cmake --build --preset release`.
6. Test with `ctest --preset release`.

Use the `OSTEOCORE_BUILD_APP=OFF` and `BUILD_TESTING=ON` options if geometry
tests should be built without a Qt installation.

## Enterprise packaging

The recommended enterprise package is MSIX for Windows 10/11 managed desktop
deployment. MSI/MSI transformations are available as a fallback for MDM, SCCM or
Intune Win32 packaging environments that cannot consume MSIX.

Build all package formats after a successful Release build:

```powershell
cmake --build build --config Release --target package
```

Generated files are written to `dist/msix` and `dist/msi`. The MSIX package is
unsigned unless a certificate is supplied. Generate a local test certificate and
package with:

```powershell
powershell.exe -ExecutionPolicy Bypass -File packaging/msix/Build-Msix.ps1 -GenerateTestCertificate
```

For enterprise signing, supply a real PFX and password:

```powershell
powershell.exe -ExecutionPolicy Bypass -File packaging/msix/Build-Msix.ps1 `
  -CertificatePath "C:\Certificates\OsteoCore.pfx" `
  -CertificatePassword "<certificate-password>"
```

The MSIX Publisher subject must exactly match the certificate subject. Replace
`CN=OsteoCore Development` and `OsteoCore Development` only with approved
organization identity values.

Silent MSI installation and removal:

```cmd
msiexec.exe /i OsteoCore.msi /qn /norestart /l*v OsteoCore-install.log
msiexec.exe /x OsteoCore.msi /qn /norestart /l*v OsteoCore-uninstall.log
```

Run a package integrity and application smoke test:

```powershell
powershell.exe -ExecutionPolicy Bypass -File packaging/Test-Packages.ps1
```

MSIX desktop applications use the full-trust desktop capability. No
`broadFileSystemAccess` capability is requested; STL and STEP file selection
remains available through normal Qt file dialogs.

The main window is implemented in `src/MainWindow.h/.cpp`, and the native OCCT
OpenGL view in `src/OcctViewWidget.h/.cpp`. STL meshes are presented through OCCT
`Poly_Triangulation` faces rather than through VTK or a separate mesh backend.

After an STL is loaded, the application automatically creates OCCT triangulation
data and evaluates a linear mesh analysis: triangle/node/face counts, surface
area, bounding box, degenerate triangles, open edges and non-manifold edges.
The analysis remains in STL model coordinates and does not infer physical units,
clinical entry/exit conditions or a drilling plan.
