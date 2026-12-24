# What VoxelKit embeds from others

The library and the command line embed nothing. The viewer embeds:

| What | Where | Licence |
|---|---|---|
| [WebFront](https://github.com/BareNative/WebFront) | fetched at configure time; its page-side modules of regions and of services are copied in `viewer/ui/vendor` | see `viewer/ui/vendor/regions.LICENSE` and `viewer/ui/vendor/services.LICENSE` |
| [React](https://react.dev) and React DOM | in `viewer/generated/VoxelKitUI.hpp` | MIT |
| [Motion](https://motion.dev) | in `viewer/generated/VoxelKitUI.hpp` | MIT |
| [Inter](https://rsms.me/inter/), through `@fontsource-variable/inter` | in `viewer/generated/VoxelKitUI.hpp` | SIL Open Font License 1.1 |
| [WebView2](https://developer.microsoft.com/microsoft-edge/webview2/) loader | fetched by WebFront at configure time | Microsoft, BSD-style |

`viewer/webfront-packages.lock.json` gives the exact version of each package of the page. The volumes of the gallery are not
embedded: the README lists them with their authors.
