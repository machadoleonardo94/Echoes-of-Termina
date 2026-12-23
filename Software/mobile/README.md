# Echoes — Android app

> **Status:** draft · verified 2026-12-22 · owner mobile

Prototype companion app for the mask. It finds the mask on the network, shows its
status, controls playback, volume and lights, and manages the files on its card through the
console's [HTTP routes](../../Docs/spec/console-api.md). Android only, for local developers; it is
not published to a store.

**Try it without a mask** runs the app against a built-in pretend mask.

## Layout

| Path | Role |
|---|---|
| `src/client.ts` | the mask's API, no page code |
| `src/support.ts` | what each board and firmware build can do |
| `src/transport.ts` | native HTTP; the mask sends no CORS headers, so `fetch()` cannot be used |
| `src/demo.ts` | the pretend mask |
| `src/main.ts`, `index.html`, `src/style.css` | the page, connection and Player tab |
| `src/files.ts`, `src/lights.ts` | the Files and Lights tabs |
| `src/dom.ts` | messages, menus and questions |
| `src/upload.ts`, `MaskUploadPlugin.java` | file picker and streamed upload, native |
| `android/` | the Capacitor Android project |

## Commands

Needs Node 24, JDK 21 and the Android SDK (`JAVA_HOME` and `ANDROID_HOME` set).

```powershell
npm ci
npm run dev      # in a browser; only demo mode can connect there
npm test
npm run sync     # build the page and copy it into android/
cd android; .\gradlew.bat installDebug
```

## Different masks

`src/support.ts` is the only place that decides whether a mask can do something. It trusts
what `/api/info` reports (PSRAM, LED limit, features) and uses the build number only for
what no reply states. The client refuses an unsupported action before sending it, and the
page shows the reason. Add a rule there with every feature that a board or an older build
may lack.

To see another mask in the demo, run `npm run dev` and add its details to the address, for
example `?build=65` or `?psram=true&build=90`.

## Release build

```powershell
npm run sync
cd android; .\gradlew.bat assembleRelease
```

Raise `versionCode` and `versionName` in `android/app/build.gradle`, and `version` in
`package.json`, which the app shows; Android refuses
an update whose code did not rise. The key and its `keystore.properties` live outside the
repository in `~/Android/echoes-signing/` (`ECHOES_SIGNING` can name another properties
file). Without them the APK is unsigned and will not install. An APK signed with a new key,
or a debug build, installs only after the old app is uninstalled.

## Known limits

- Android does not always resolve `echoes.local`. Enter the mask's address once; the app
  remembers it.
- Files cannot be added while music plays; the mask refuses the write.
- Upload is tested from a phone against a local receiver, not yet against a mask.
- The mask turns its radio off after five idle minutes and status polling does not keep
  it on. Wake it with its button. From build 67 the console's Network card can keep the
  radio on while playing or always.
- In Bluetooth mode the mask has no console, so the app cannot reach it.
- On the mask's own hotspot, Android may prefer mobile data. Turn mobile data off if the
  app cannot find the mask there.
