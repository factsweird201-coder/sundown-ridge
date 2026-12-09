# Blender: install MakeHuman asset packs into MPFB's user data dir (with zip-slip checks).
import bpy, sys, os, zipfile, glob
from bl_ext.user_default.mpfb.services import LocationService, AssetService
data_dir = os.path.realpath(LocationService.get_user_data())
print("MPFB user data:", data_dir)
for z in sorted(glob.glob(sys.argv[-1] + "/*.zip")):
    chk = AssetService.check_asset_pack_zip(z)
    print(os.path.basename(z), "check:", chk)
    with zipfile.ZipFile(z) as zf:
        for m in zf.infolist():
            dest = os.path.realpath(os.path.join(data_dir, m.filename))
            if not dest.startswith(data_dir + os.sep) and dest != data_dir:
                raise SystemExit("unsafe path in zip: " + m.filename)
        zf.extractall(data_dir)
AssetService.update_all_asset_lists()
print("done")
