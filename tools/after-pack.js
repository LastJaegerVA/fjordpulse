// electron-builder afterPack hook. On Windows builds made from Linux, sets the app's icon and
// version info in Fjordpulse.exe with resedit (pure JavaScript, so no Wine is needed).
// Copyright (c) 2026 Jonas Olsen-Sund (LastJaegerVA). MIT License.
const fs = require('fs');
const path = require('path');

exports.default = async function afterPack(ctx) {
  if (ctx.electronPlatformName !== 'win32') return;
  const ResEdit = await import('resedit');
  const { NtExecutable, NtExecutableResource, Resource, Data } = ResEdit.default || ResEdit;
  const exePath = path.join(ctx.appOutDir, `${ctx.packager.appInfo.productFilename}.exe`);
  const version = ctx.packager.appInfo.version;
  const exe = NtExecutable.from(fs.readFileSync(exePath), { ignoreCert: true });
  const res = NtExecutableResource.from(exe);
  const icon = Data.IconFile.from(fs.readFileSync(path.join(__dirname, '..', 'build', 'icon.ico')));
  Resource.IconGroupEntry.replaceIconsForResource(res.entries, 1, 1033, icon.icons.map((i) => i.data));
  const [vi] = Resource.VersionInfo.fromEntries(res.entries);
  const v = version.split('.').map((n) => parseInt(n, 10) || 0);
  vi.setFileVersion(v[0], v[1], v[2], 0, 1033);
  vi.setProductVersion(v[0], v[1], v[2], 0, 1033);
  vi.setStringValues({ lang: 1033, codepage: 1200 }, {
    FileDescription: 'Fjordpulse', ProductName: 'Fjordpulse', CompanyName: 'LastJaegerVA',
    LegalCopyright: 'Copyright (c) 2026 Jonas Olsen-Sund (LastJaegerVA). MIT License.',
    OriginalFilename: 'Fjordpulse.exe', InternalName: 'Fjordpulse', FileVersion: version, ProductVersion: version,
  });
  vi.outputToResourceEntries(res.entries);
  res.outputResource(exe);
  fs.writeFileSync(exePath, Buffer.from(exe.generate()));
};
