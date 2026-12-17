# SheetFit Router

SheetFit is a Windows x64 desktop application for DXF nesting, NC generation, and toolpath simulation.

Download `SheetFit.exe` from GitHub Releases and keep it in a folder you can write to. At startup SheetFit checks the latest stable GitHub release. Choose Yes to download and verify the update, replace the executable, and reopen SheetFit. The last executable is kept beside the updated app with a `.sheetfit-previous` suffix.

## Import a cut list

Choose **Add Parts** for one or more DXFs. To import a cut list, start with an empty job and use the same button. Select one project ZIP or its Sheet Metal Order List PDF, or navigate inside the extracted project and click **Use folder**. Drag and drop accepts the same inputs. Choose one thickness and material group or **Import All**. With Import All, use the group selector to nest and review each group separately. SheetFit retains the nests while the window is open. SheetFit uses the Total Qty column. The importer supports the positioned-text PDF layout used by the supplied project format.

## Press brake preview

Open the **Press Brake** tab beside **Stock Order**, then double-click a part or choose **Open Bend Simulation**. The local 2D viewer opens in your browser. It reads supported bend layers and matching PDF drawings. Check the order, rotations and example tool dimensions before interpreting the sectional clearance estimates. This preview cannot confirm a safe machine setup. See the [press brake guide](PRESS_BRAKE.md) for limits.

## Stock Order

After importing a cut list, open **Stock Order** to compare sheet counts for 1200 x 2400 mm and 1500 x 3000 mm. Each row recommends quantities to buy for a single plan, allowing mixed sizes for laser groups and only 1200 x 2400 mm for router groups. SheetFit ranks the layouts it finds by their total purchased sheet area. Estimates use a zero part gap for steel and aluminium up to 6 mm and retain the configured part gap for router materials. The sheet border applies to both.

**Export PDF** saves the sheet purchase quantities and any structural length quantities found in a supported Assembly PDF cut list. Structural orders keep profiles and materials separate and use 6500 mm aluminium and 8000 mm steel stock. Length estimates exclude saw kerf and end trims.

## Build and release

On x86-64 Linux or WSL with Python 3, GCC, and GNU binutils with the i386pep target, run `python3 build.py`. For a release, update `SHEETFIT_MAJOR` and `SHEETFIT_MINOR` in `update.h`, then publish a stable GitHub release tagged with `v` followed by the version (for example, `v1.32`). Attach the built executable as `SheetFit.exe`.

## MultiCam test mode

In the **Send** step, **Send to Router** uploads a supported job with one or more sections through the AXYZ WinUSB converter and checks the controller acknowledgement, byte count, and checksum. It does not start the router. Direct transfer is experimental and has not been tested on the physical controller. ToolPath remains available for production transfers.
