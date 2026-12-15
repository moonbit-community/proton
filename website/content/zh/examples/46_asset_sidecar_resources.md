# HTML 与静态资源

本例加载 HTML 入口及独立的 JavaScript、CSS 和 worker 文件，展示页面从应用资源加载时如何组织文件和相对路径。

[46_asset_sidecar_resources](https://github.com/moonbit-community/proton/tree/2a7441f1181840d0fd6965f8314c84b5d33a5c49/examples/46_asset_sidecar_resources) · 关键文件：[main.mbt](https://github.com/moonbit-community/proton/blob/2a7441f1181840d0fd6965f8314c84b5d33a5c49/examples/46_asset_sidecar_resources/main.mbt), [app/app.html](https://github.com/moonbit-community/proton/blob/2a7441f1181840d0fd6965f8314c84b5d33a5c49/examples/46_asset_sidecar_resources/app/app.html), [app/app.js](https://github.com/moonbit-community/proton/blob/2a7441f1181840d0fd6965f8314c84b5d33a5c49/examples/46_asset_sidecar_resources/app/app.js), [app/app.css](https://github.com/moonbit-community/proton/blob/2a7441f1181840d0fd6965f8314c84b5d33a5c49/examples/46_asset_sidecar_resources/app/app.css), [app/worker.js](https://github.com/moonbit-community/proton/blob/2a7441f1181840d0fd6965f8314c84b5d33a5c49/examples/46_asset_sidecar_resources/app/worker.js)

## 行为

`asset()` 在 `https://proton.localhost/app.html` 提供原始 `app.html`，以其所在目录为资源根目录。脚本、样式、worker 和页面导航均相对于文档 URL 解析。页面自行声明的 `<base>` 正常改变解析基准，Proton 不会注入该元素。示例还提供另一个页面，以及显式指定 base URL 的页面。

```moonbit
async fn main {
  let app = @proton.asset(
    "Asset Sidecar Resources",
    "46_asset_sidecar_resources/app/app.html",
    width=760,
    height=500,
    debug=true,
  )..capability(@proton_extension.capability(extension()))
  app..identifier("dev.proton.46-asset-sidecar-resources").run_or_abort()
}
```

## 实现说明

asset 入口指定资源树中的 HTML 文档。相邻脚本、样式和 worker 源码仍是独立文件，因此打包后必须保持相对 URL 有效。扩展注册与资源入口选择是两件独立的事。

使用此示例时，保留资源目录结构，并在打包配置中包含该目录。关闭开发服务器后验证产物；开发 URL 正常不证明附属资源已经打包。

## 运行

完成[源码检出与运行时安装](../introduction/installation.md#源码与运行时)后，在仓库根目录执行：

```sh
moon -C examples run 46_asset_sidecar_resources --target native
```

## 限制与使用边界

`moon -C examples` 将 examples 目录选作工作目录，用于解析相对资源路径。分发时必须包含完整资源树，不能只带 HTML。
