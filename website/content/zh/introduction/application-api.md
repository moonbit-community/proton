# 应用 API 参考

根包 moonbit-community/proton 是公开应用入口。运行前使用 App 构建器；运行中使用上下文和句柄。CLI 项目元数据不能代替运行时配置。

| 领域 | 所属对象／入口 | 参考 |
| --- | --- | --- |
| 启动、ready、退出与任务清理 | App、ApplicationContext、生命周期钩子 | [生命周期](#应用生命周期) |
| 窗口声明、实例与子浏览器 | App、WindowManager、WindowHandle、ViewHandle | [窗口](#窗口与浏览器视图) |
| 请求／响应通信 | 契约、注册器、客户端 | [命令](#命令) |
| 前端通知与订阅有效期 | emitter、客户端订阅 | [事件](#事件) |
| 宿主操作与 renderer 授权 | App.capability、扩展范围 | [能力](#扩展与能力) |
| Cookie、浏览器存储与代理 | SessionHandle、启动构建器 | [浏览器会话](#浏览器会话) |
| 签名应用更新 | App.update_channel、PendingUpdate | [自动更新](#应用更新) |
| 进程所有权与激活 | 单实例构建器、上下文方法 | [进程控制](#进程控制与指标) |
| 路径、文件与构建元数据 | 项目配置、应用路径 | [Configuration](../configuration/project.md) |

完整方法、类型化错误和默认参数见[API 索引](https://github.com/moonbit-community/proton/blob/f621e8ce2a37d2723fab051c6f4c36aa5387f474/proton/pkg.generated.mbti)。本页说明各入口的适用场景、状态所有权，以及启动、取消和退出期间的行为。

## 应用生命周期

`App` 描述启动前的应用配置，通过 Proton 根包创建，在 MoonBit 异步运行时中执行。Proton 在初始化期间接入原生事件循环，应用代码不负责安装或轮询另一个 UI 循环。

**入口来源**

| 构造函数 | 入口 |
| --- | --- |
| `html(title, html, ...)` | 内联 HTML 文档 |
| `url(title, url, ...)` | URL |
| `file(title, path, ...)` | 本地 HTML 文件 |
| `asset(title, path, ...)` | 托管应用资源入口 |

各函数返回 `App` 构建器，共同选项包括宽度、高度、调试模式和是否允许调整大小。主窗口入口属于 `WindowConfig`；需要替换主窗口声明时，调用 `App.main_window(config)`。

HTTP(S) 入口按浏览器规范化后的 origin 授予 bridge 权限。例如，
`http://[0:0:0:0:0:0:0:1]:5173/` 和 `http://[::1]:5173/` 的 origin 相同。

`file` 和 `asset` 在 `https://proton.localhost/<filename>` 提供原始 HTML，以入口文件所在目录作为资源根目录。相对路径的脚本、样式、图片和导航遵循浏览器正常的 URL 解析规则。Proton 不插入 `<base>` 元素，也不改写文档；页面自行声明的 `<base>` 保持正常作用。内联 `html` 入口不自动获得文件系统资源根目录。参见[资源示例](../examples/46_asset_sidecar_resources.md)。

**配置应用**

`config`、`debug`、`add_window`、`on_*` 回调注册等配置方法原地修改同一个 `App`，返回 `Unit`。使用瀑布语法 `..` 在连续配置时保留应用值：

```moonbit
let app = @proton.html("Hello", "<h1>Hello</h1>")
  ..config(@proton.load_config())
  ..debug()

app.single_instance()
app.run()
```

直接调用 `app.single_instance()` 返回 `Unit`。构造函数仍返回 `App`；`app.name()` 等查询保留各自的返回类型，`run()` 和 `run_or_abort()` 仍是普通异步调用。

迁移原有构建链时，将配置调用前的 `.` 改为 `..`，查询和最终的 `run()` / `run_or_abort()` 保留单点。返回类型的变化不影响配置校验和注册顺序；生命周期及回调迁移见下文。

**应用身份**

`@proton.load_config()` 返回完整的类型化 `AppConfig`，加载失败时立即抛出错误。直接从该值读取 `identifier`、`backend`、`frontend` 和 `package_config`。通过 `app.config(config)` 安装配置，它与 `app.identifier(...)` 互斥。identifier 是稳定的应用身份，与窗口标题、产品名称和版本不同。

`app_path()`、`resource_dir()` 和 `is_packaged()` 描述执行环境。开发路径与打包资源的位置不同，前端 URL 也不是后端文件系统路径。

**钩子与状态所有权**

| 钩子 | 含义 |
| --- | --- |
| `setup(callback)` | 等待应用初始化完成后再打开初始窗口 |
| `setup_window(callback)` | 等待每个窗口实例的就绪初始化完成 |
| `WindowConfig.close_handler` | 窗口关闭前的异步允许／拒绝决策 |

`setup` 和 `setup_window` 追加需要等待的生命周期操作，不是 `on_*` 观察通知，也不是会替换前值的 `set_*_handler` 决策入口。初始化错误会使启动失败。只在所属作用域仍然有效时注册清理。

获取资源后立即通过 `ApplicationContext.add_cleanup` 或 `WindowContext.add_cleanup` 注册清理。清理等待所属子任务结束，按注册顺序逆序执行，并受到取消保护。即使初始化随后失败或取消，已注册的清理仍执行；清理失败会汇总，不会跳过其余清理。窗口重开后拥有新的作用域。

应用和窗口上下文提供任务组与窗口管理器。窗口上下文还提供窗口句柄和事件发送器。窗口状态不应比其引用的资源存活更久。

**运行应用**

调用 `run()` 启动已配置的应用，并等待其生命周期结束。它是异步方法，失败时抛出 `AppRunError`；`run_or_abort()` 则报告失败并中止。下面分别说明启动过程、任务所有权和退出行为。

**启动顺序**

启动先校验配置、解析身份与路径、初始化日志，并在启用单实例时获取锁。次实例成功转发激活请求后返回，不会创建自己的应用运行时。

主实例先同步通知 `on_session_created` 观察者，再等待 `setup` 回调。之后打开尚未由 setup 打开的启动窗口，等待所需 bridge 初始化，并等待每个初始窗口的 `setup_window` 完成。初始窗口激活成功后应用才 ready；声明窗口或收到创建通知不等于 ready。

应用 setup 回调可以等待 `context.windows().create(id, config)`。已提交的退出会停止启动；被拒绝的退出请求会保留应用运行，提出 quit 请求本身不等于已提交退出。

**任务与清理所有权**

应用任务放入应用 task group，窗口任务放入窗口 task group。退出时相应作用域取消并等待收尾；仅仅持有窗口句柄，不会使作用域之外的后台工作自动拥有正确的生命周期。

setup 回调返回 `Unit`，资源由普通闭包捕获。调用 `context.add_cleanup` 时就会将清理操作登记到当前运行作用域；随后初始化失败或取消，仍会执行已登记的清理。清理不能向正在结束的任务组启动新任务。清理失败与原始错误一起出现在 `AppRunError` 中，不会覆盖原始诊断。应用清理错误使用 `ApplicationShutdown(detail)`，窗口清理错误使用 `WindowClose(window, detail)` 标明所属窗口声明。

窗口 setup 与它注册的清理管理窗口状态；创建通知和浏览器事件用于观察。renderer 导航或崩溃时，原生窗口仍可能存活，页面任务与订阅还必须遵守[命令](#命令)和[事件](#事件)说明的页面有效期。

**退出决策与强制退出**

默认的 `LastWindowClosedPolicy::Quit` 在最后窗口关闭后请求退出；`KeepRunning` 保留应用运行，直到显式调用 quit 或 exit。浏览器和子视图必须完成销毁，运行时才能正常退出。

| 操作 | 契约 |
| --- | --- |
| `context.quit(exit_code=0)` | 请求正常退出，可以被取消 |
| `context.exit(exit_code=0)` | 强制退出并终止进程，包括退出码为零时 |
| `handle.close()` | 请求关闭该窗口，受其关闭拦截器约束 |

正常退出依次执行 set_before_quit_handler、各窗口的关闭决策、窗口关闭后的 set_will_quit_handler。`ApplicationQuitDecision::Prevent` 取消退出；窗口拒绝关闭也会取消整个退出请求。取消不会重新创建已经关闭的窗口。on_quit 在运行时清理前观察最终退出码，不能再否决退出。

强制退出跳过可取消的决策，包括已经等待中的决策，但仍执行最终退出通知与运行时清理，因此不同于从外部杀死进程。已经安排的 relaunch 在清理后、进程终止前启动。

普通退出以零状态成功完成时，`App.run()` 返回；非零状态的普通退出会以该状态终止进程。强制退出即使状态为零也会终止。必需的收尾不能只写在 run() 后面。

## 命令

命令是跨渲染器与宿主边界的类型化请求／响应操作。载荷经过序列化；共享 MoonBit 类型不会共享内存，也不会让前端直接执行后端代码。

**契约与绑定**

| API | 约定 |
| --- | --- |
| `proton_contract.command[Request, Response](name)` | 声明类型化应用路由，不注册处理器 |
| `App.commands(register, targets?)` | 为指定渲染器目标安装应用命令绑定 |
| `CommandRegistrar.bind(command, handler)` | 绑定接收 `(CommandContext, Request)`、返回 `Response` 的异步处理器 |
| `proton_client.invoke(command, request)` | 前端异步调用，返回 `Response` 或抛出 `ClientFailure` |
| `proton_rabbita.invoke(...)` | 将成功与失败映射到 Rabbita 命令 |

后端要求 `Request` 实现 `FromJson`、`Response` 实现 `ToJson`；前端要求相反方向的转换。契约与注册错误不同于运行中请求的失败。应用路由名称必须合法且唯一；绑定和调用时都会验证描述符。

处理器上下文标识调用方，并提供 `emit_to_caller`。处理器可以等待后端异步工作。校验不通过等业务结果可以建模为响应类型，而不是通信失败。

**JavaScript 接口**

注入的 bridge 将应用方法暴露为 `window.__MoonBit__.app.<name>(request)`。调用返回 Promise，失败时 reject。应用路由使用 `app:`，扩展操作使用 `ext:`。普通浏览器页面没有注入的原生 bridge。

**请求作用域与页面失效**

每个获准执行的请求有自己的命令作用域，等待的工作、子任务和延迟清理都属于该请求。处理器或作用域内清理失败属于请求失败（handler_failed），不表示应终止应用。真正的运行时基础设施失败仍是应用级错误。

导航、renderer 终止或 bridge 失败会使旧页面的待响应请求失效。一次 bridge 尝试失败后，该失败页面不能继续发起新的应用命令，直到建立新的有效尝试。正常初始化期间允许请求，不要求所有请求都等到 ready，以免阻断初始化工作。

调用方取消及页面失效会停止等待并请求取消未完成工作，都不会回滚已经执行的业务副作用。重试不能重复执行的操作，应使用业务操作标识或事务。消息成功提交也不能被当作业务执行成功。

**取消**

`proton_client.invoke_with_callbacks` 返回取消函数，用于取消响应观察并请求取消通信；迟到的响应会被忽略。异步 `invoke` 所在任务取消时，也会取消待完成请求。取消不保证撤销后端已经执行的操作。

**客户端错误**

| 变体 | 含义 |
| --- | --- |
| `BridgeUnavailable` | 原生 bridge 不存在 |
| `InvalidContract` | 命令或事件描述符不合法 |
| `RemoteFailure` | 后端拒绝，携带 code、message 和可选 detail |
| `TransportFailure` | 通信失败 |
| `ResponseDecode` | 响应无法解码为声明的类型 |
| `RequestCancelled` | 待完成请求被取消 |

**命令错误码**

`RemoteFailure.code` 用于识别失败类型，无需解析错误消息：

| 错误码 | 含义 |
| --- | --- |
| `invalid_payload` | 请求不符合命令的输入类型 |
| `unknown_op` | 请求的操作未注册 |
| `handler_failed` | 命令处理函数抛出错误 |
| `host_closed` | 命令宿主已关闭 |
| `permission_denied` | 页面没有调用该操作的权限 |

根据错误码处理失败，并将未识别的错误码作为其它远程失败处理。完整后端诊断保留在应用日志中；开发模式下也会包含在 `detail` 中，`message` 始终是面向调用方的说明。预期业务结果应放在命令的响应类型中。

**资源限制**

Proton 不对命令载荷设置固定的大小上限。载荷通过 JSON 序列化，仍受可用内存与底层传输约束。大消息会增加序列化、复制和解析开销。

0.11.5 没有固定的全局并发请求准入上限。应用仍应根据资源和顺序要求限制昂贵工作；bridge 不会将彼此独立的业务操作自动串行为事务。

## 事件

事件是从宿主发往渲染器的类型化通知，没有响应值。`proton_contract.event[Payload](name)` 仅声明描述符，不安装监听器，也不保留历史通知。

**发送目标**

| API | 目标与有效期 |
| --- | --- |
| `CommandContext.emit_to_caller(event, payload)` | 发起当前命令的页面 |
| `WindowContext.events()` | 获取窗口事件发送器 |
| `WindowEventEmitter.emit(event, payload)` | 关联窗口仍存活时向其发送 |

宿主载荷要求实现 `ToJson`。窗口发送器的有效期受窗口生命周期约束；保存在应用状态中的发送器应在窗口关闭时移除。发送事件不意味着向全部窗口广播。

**订阅**

`proton_client.subscribe(event, listener, failure)` 通过 `FromJson` 解码载荷，返回 `Subscription`。`Subscription.close()` 释放监听器。订阅建立可能抛出 `ClientFailure`；事件解码失败通过 failure 回调报告 `EventDecode`。

`proton_rabbita.subscribe` 将订阅所有权接入 Rabbita，选项包括订阅 key、重试次数、ready 命令和 client 覆盖。完整签名见 [Rabbita API](https://github.com/moonbit-community/proton/blob/f621e8ce2a37d2723fab051c6f4c36aa5387f474/rabbita/pkg.generated.mbti)。

JavaScript 接口为 `window.__MoonBit__.app.on(name, callback)`。回调接收包含 `payload` 的事件对象；注册返回取消订阅函数。

**传递语义**

- 订阅之前错过的通知不会重放。
- 命令响应与事件是独立传递，二者的相对顺序不是应用同步约定。
- 释放监听器后停止观察；事件不是持久队列或确认协议。
- 状态变化通知可以使前端查询失效；权威快照通过命令获取。

**订阅有效期与状态同步**

订阅属于当前 renderer 文档或 UI 组件，所属对象销毁时应关闭订阅。重新加载会创建新文档，需要重新订阅；原生窗口继续存在不代表 JavaScript 监听器跨 reload 保留。

同步状态时，先订阅再读取初始快照，用事件使快照失效，并忽略已经被新查询替代的响应。先订阅消除了初次读取前的监听空档，但不会让两条独立消息成为原子事务。需要识别旧快照或遗漏变更时，应在业务数据中加入 revision。

on_window_created、on_render_process_gone 等应用生命周期通知是宿主回调，不是 proton_contract 前端事件。它们注册在 App 构建器上；前端也需要相关信息时，再通过命令或显式事件传递。

[事件教程](../tutorial/events.md)演示订阅与清理；[Todo 教程](../tutorial/isomorphic.md)演示通知失效后重新查询快照。

## 窗口与浏览器视图

启动窗口配置属于 `App`，动态创建属于 `WindowManager`，运行中的窗口操作属于 `WindowHandle`。浏览器导航和开发者工具属于 `WebContentsHandle`，通过 `WindowHandle.web_contents()` 获取。

**配置与创建**

`WindowConfig(title, entry, ...)` 是可复用的配置，包含页面入口、尺寸、主题、标题栏、初始 `views`、关闭处理器和 web-contents 策略。`App(config)` 指定 ID 为 `main` 的主窗口；`App.add_window(id, config)` 在启动时创建附加窗口；`App.main_window(config)` 替换主窗口的启动配置。这些方法都不会修改运行中的窗口。

`ApplicationContext.windows()` 和 `WindowContext.windows()` 提供 `WindowManager`。异步方法 `create(id, config)` 直接创建窗口，无需预先注册，返回已激活的 `WindowHandle`。复用配置并传入不同 ID 即可创建多个实例。注册或创建时会复制配置中的 views 数组；各实例拥有独立的原生窗口、子视图和清理作用域。

ID 会去除首尾空白，必须非空，并且在活动窗口（包括仍在启动的窗口）中唯一。重复创建抛出 `AlreadyOpen`；退出期间创建抛出 `ApplicationQuitting`。启动时注册附加窗口不能使用 `main`，但后台应用可以在主窗口关闭后用保存的配置重新创建 `main`。标题是显示文本，不是身份。`single_instance()` 限制进程数量，不限制窗口数量。

**权限与实例生命周期**

命令和扩展在 `App` 上注册一次。用 `RendererTarget::entry(window="editor-1")` 授权指定 ID，或用 `RendererTarget::entry_prefix("editor-")` 授权一组窗口；`bundled` 和 `bundled_prefix` 授权打包页面。前缀必须非空。窗口 ID 匹配不会绕过来源检查；精确 ID 可以指向后续才创建的窗口。动态窗口不会自动复制 `main` 的权限。

重叠的目标不会自动合并。同一命令 capability 中，两个目标若解析为某个窗口的同一来源，会导致 `InvalidRendererCapability`；扩展授权重复覆盖同一扩展和来源时也一样。例如，在同一目标列表中同时使用 `entry(window="editor-1")` 和 `entry_prefix("editor-")`，会拒绝创建 `editor-1`。若前缀已覆盖所需窗口，只保留前缀目标即可。

激活提交前取消调用，会丢弃排队的创建操作，或关闭该操作已创建的实例。激活提交后窗口属于应用，随后取消调用方不会将它关闭。`close()` 发起销毁请求且可以被拒绝；`hide()` 保留实例及其任务。窗口资源应通过生命周期清理释放。

旧实例关闭后可以复用 ID。使用 `create` 返回的句柄或通过 `find` 获取新实例；旧窗口及其子视图句柄仍然失效。句柄由运行时创建，不应自行构造或复制内部表示。

`NewWindowDecision::OpenInWindow(id)` 导航已有窗口。若要为弹出页面创建新窗口，先在异步新窗口处理器中等待 `windows.create(id, config)`，再返回该决策。

**窗口查找与浏览器就绪**

`WindowManager.find(id)` 返回当前活动实例，其中包括仍在启动的窗口。它不会等待原生浏览器初始化、页面加载或命令桥接就绪。获取 `WebContentsHandle` 同样不会等待这些条件。

这三个条件各有不同含义：

- 原生浏览器初始化完成后，才能进行 `WebContentsHandle.state()` 等浏览器查询。启动期间，查询可能因浏览器尚未初始化而抛出 `WindowSessionError::OperationFailed`。不能假定所有浏览器操作都会排队等待初始化完成。
- 页面加载针对当前导航。需要已加载页面的操作，应观察对应窗口或视图的 `on_web_contents_event`，再核对目标 URL 和页面状态。`DidFinishLoad` 表示加载状态转为空闲，本身不能证明目标导航成功；还需要单独处理 `LoadFailed`。
- 命令桥接就绪针对与当前页面的通信。拥有浏览器句柄或收到加载完成事件，都不能单独证明桥接已经就绪。

操作应与其实际需要的条件同步。在 `find()` 后等待固定时长不能保证就绪，导航或关闭也可能使此前的观察结果失效。

**运行时操作**

| 领域 | `WindowHandle` 操作 |
| --- | --- |
| 显示与焦点 | `show`、`hide`、`focus`、`is_visible`、`is_focused` |
| 几何 | `bounds`、`set_bounds`、`position`、`set_position`、`content_size`、`set_content_size` |
| 窗口状态 | `minimize`、`maximize`、`restore`、`set_fullscreen` |
| 外观 | `set_theme`、`set_background_color`、`set_title`、`set_menu` |
| 生命周期 | `close` |

原生操作可能抛出 `WindowSessionError`。句柄不是永久有效的：窗口关闭时，应释放窗口所属状态以及保留的事件目标。隐藏的窗口仍然存活。

**关闭语义**

`WindowConfig.close_handler` 配置异步回调；回调接收窗口句柄，返回 `WindowCloseDecision::Allow` 或 `Deny`。`WindowContext.add_cleanup` 是关闭后的清理钩子，不能否决关闭。最后窗口关闭策略默认为 `Quit`；`KeepRunning` 让应用在无窗口时继续运行，需要应用提供显式退出入口。参见[应用生命周期](#应用生命周期)。

**子浏览器视图**

`WindowConfig.views` 在主窗口或附加窗口声明初始视图；`WindowHandle.add_view` 动态创建视图并返回 `ViewHandle`。视图是窗口内部承载的子浏览器，不是第二个顶层窗口。其边界以左上角为原点，显示状态和 z-order 独立于主页面。`remove_view` 移除子视图。关闭父窗口也必须完成子浏览器销毁。

**浏览器与子视图边界**

`WindowHandle.web_contents()` 和 `ViewHandle.web_contents()` 都返回 `WebContentsHandle`。导航、脚本执行、缩放、音频、开发者工具、打印、下载及会话访问使用这个共同句柄。子视图几何、显示、层级和移除保留在 `ViewHandle`，原生窗口控制保留在 `WindowHandle`。子页面导航不会导航主页面。

使用 `App.on_web_contents_event` 订阅主页面和子页面事件。回调携带共同句柄：`window_id()` 标识所属窗口，主页面的 `view_id()` 为 `None`。句柄绑定特定原生实例，复用声明 id 不会使旧句柄恢复有效。子视图不获得应用命令桥接。

on_render_process_gone 同时覆盖主页面和子视图，无需额外订阅 on_web_contents_event。renderer 终止会使页面工作失效，但不等于正常关闭窗口。应用根据终止详情决定重新加载还是展示恢复界面，并在导航后重新建立页面订阅。

视图声明只设置初始几何信息，不提供自动布局。父窗口内容布局变化时，由应用更新子视图边界。

**PDF 输出**

`WebContentsHandle.print_to_pdf(path, options?)` 是异步方法，成功完成后返回 `Unit`。在异步上下文调用并就地处理错误，无需订阅完成事件或关联请求编号。主页面和子页面的并发调用分别匹配完成结果。页面关闭、renderer 终止或应用退出会唤醒待完成的调用。取消只停止等待，不会终止底层原生打印任务，目标文件仍可能生成。

**平台行为**

`WindowThemePreference` 控制窗口主题，`system_appearance()` 返回系统外观，二者是不同概念。标题栏样式和原生控件因平台而异。红绿灯位置设置适用于 macOS；使用叠加标题栏时，前端布局需要考虑原生控件占用的空间。

在 Linux 桌面环境（包括 GNOME Wayland 等通过 Xwayland 运行的会话）中，原生窗口帧焦点会转发给当前活动的主页面或子视图，使文本输入和键盘导航正常到达网页内容，同时保持原生菜单栏快捷键可用。

`TitlebarStyle::Overlay` 适用于 macOS、Windows 和 Linux。叠加标题栏页面通过 `await window.__MoonBit__.getTitlebarArea()` 查询可用区域，返回 CSS 像素单位的 `{ x, y, width, height }`，不可用时返回 `null`。在布局时及窗口缩放后查询，由应用将结果应用到 CSS。拖动区域内的交互控件需要设置 `-webkit-app-region: no-drag`。

### Windows 自定义叠加标题栏

对于以 `TitlebarStyle::Overlay` 创建的 Windows 窗口，应用宿主可以选择自行绘制窗口按钮，使其与应用标题栏一致：

```moonbit
window.set_titlebar_overlay(Some({
  height: 48,
  background_color: "#2b2b2b",
  symbol_color: "#f0f0f0",
}))
```

`height` 的单位是窗口 DIP，不随浏览器缩放变化；低于 16 DIP 的高度会被拒绝。
两种颜色都必须是不透明的 `#RRGGBB`。应用标题栏的高度或主题变化时，可重新调用接口，再以
`window.titlebar_area()`（MoonBit）或 `getTitlebarArea()`（JavaScript）查询页面布局区域。
两者返回相同的可用矩形，单位是 **CSS 像素**；全屏时不返回矩形，也不显示按钮。
退出全屏时，按钮恢复为进入前的样式。

未配置时使用系统按钮；配置后传入 `None` 可恢复系统按钮。在非叠加标题栏窗口、
无窗口模式或其他平台调用此接口会抛出 `WindowSessionError`。配置接口由应用宿主调用，
默认 JavaScript 桥接不提供配置入口。[叠加标题栏示例](https://github.com/moonbit-community/proton/tree/f621e8ce2a37d2723fab051c6f4c36aa5387f474/examples/48_titlebar_overlay)
演示了如何注册应用命令并将返回的区域应用到页面。

**无障碍与无窗口执行**

Web 内容使用 Chromium 原生无障碍树。页面应提供语义化 HTML、ARIA、键盘导航和可见焦点。默认遵循平台无障碍策略；`App.accessibility(AccessibilityMode::AlwaysEnabled)` 使无障碍树在整个运行期间保持可用。参见[各平台无障碍行为](https://github.com/moonbit-community/proton/blob/f621e8ce2a37d2723fab051c6f4c36aa5387f474/proton/README.md#accessibility)。

`App.headless()` 或 `PROTON_HEADLESS=1` 使用离屏渲染，不创建原生顶层窗口。原生对话框、菜单、标题栏等依赖窗口的 UI 不可用。Linux 仍需要 X11 display，例如 Xvfb。因此，浏览器自动化与原生窗口行为需要不同的验证环境。

### macOS 遮挡时继续绘制

默认情况下，窗口被完全遮挡或位于另一个 Space 时，页面可能停止绘制，原生窗口
截图可能只剩页面背景。需要持续更新原生截图的应用可以在启动前配置：

```moonbit
let app = @proton.html("Capture", "<h1>Hello</h1>")
  ..identifier("dev.example.capture")
  ..macos_render_when_occluded()
```

此应用级选项默认为 `false`，同样作用于后来创建的窗口和子视图。它不激活窗口，
也不模拟焦点，但遮挡不再使 `document.visibilityState` 变成 `hidden`，因此动画和
其他依赖页面可见性的工作可能继续执行，增加功耗。原生窗口仍可最小化和隐藏，但
此时页面也可能保持 `visible`，这些状态下的原生截图可用性不受保证。
此选项在其他平台和 headless 模式下无效。请在 `run()` 前设置；修改后需要重启
应用。在启动前传入 `enabled=false` 可以恢复默认设置。此选项自 Proton 0.9.1 起可用。

## 扩展与能力

扩展注册可复用的宿主操作。渲染器能力安装扩展后端，并向指定渲染器目标授予权限范围。添加 `proton_ext` 模块依赖仅使代码可用，不安装处理器，也不授予访问权限。

**注册与目标**

`App.capability(capability, targets?)` 配置安装与访问范围。不指定 targets 时，授权作用于主入口。`RendererTarget.entry(window=...)` 和 `RendererTarget.bundled(window=...)` 选择命名窗口的入口或打包页面目标。窗口属于同一个应用，不代表其权限自动变为全局。

应用命令使用 `app:` 路由，扩展操作使用 `ext:<extension>/<operation>`。JavaScript 通过 `window.__MoonBit__.core.invokeOp(route, request)` 调用已安装操作，返回 Promise。

**文件系统权限范围**

`proton_ext/fs.capability` 接收 `PermissionRoot`，每项将一个宿主目录与允许的操作绑定。范围由后端配置，渲染器请求不能扩大它。

| 属性 | 行为 |
| --- | --- |
| 相对根路径或请求路径 | 相对于 `resource_dir()` 解析 |
| 超出授权根目录的路径 | 拒绝，包括符号链接逃逸 |
| 根目录授权中没有列出的操作 | 不被该授权允许 |
| 文本载荷 | UTF-8 |

文件系统操作包括 `read_file`、`write_file`、`mkdir`、`readdir`、`remove`、`rmdir`、`rename`、`realpath`、`exists`、`kind` 和 `size`。扩展内部将规范路径检查和操作串行执行。

内容操作只跟随目标位于授权根目录内的已有符号链接。无法解析目标的链接会被拒绝，创建文件时也不例外。`remove`、`rename` 和 `kind(follow_symlink=false)` 操作最后的目录项，仍会解析并授权其父目录。删除或重命名链接不会修改目标。`rmdir` 拒绝最终路径为符号链接的请求，递归删除也不例外；删除链接本身应使用 `remove`。

**可用性与错误**

缺少能力声明时，路由不可用。扩展已安装时，仍可能因权限范围、参数、平台限制或操作系统错误拒绝请求。这些错误通过命令 bridge 报告；安装不意味着所有原生操作必然成功。

各能力的权限范围类型见扩展 API，主要平台差异列于下表。

**平台差异与选择**

以下是 0.11.5 已实现能力的主要边界，不承诺缺少桌面服务时仍可用：

| 能力 | macOS | Windows | Linux |
| --- | --- | --- | --- |
| 文件、路径、宿主 HTTP、子进程 | 支持 | 支持 | 支持 |
| 原生对话框 | 支持 | 支持 | 需要桌面会话和 GTK |
| 文本剪贴板 | 支持 | 支持 | 需要 `wl-clipboard`、`xclip` 或 `xsel` |
| 系统通知扩展 | 支持 | 未实现 | 未实现 |
| 托盘 | 菜单及平台事件 | 点击、右击、双击和菜单 | 依赖 AppIndicator／Ayatana 与桌面会话 |
| 桌面来源与缩略图 | 显示器；缩略图需要屏幕录制权限 | 可见有标题窗口及 GDI 缩略图 | X11/RandR 显示器；缩略图为 null |

capability 授权与操作系统授权不同。声明屏幕或媒体能力不会自动获得系统隐私权限；系统拒绝、后端不可用与应用未授权应分别处理。托盘等提供 support 查询的能力应先检查支持情况，菜单事件也比各平台鼠标手势更可移植。

**自启动**

直接传入可执行文件路径和启动参数的字面值，由 Proton 按平台规则转义。
Linux 写入 XDG 自启动 desktop entry，并依赖 `/usr/bin/env`，使含 `%` 的可执行路径
可以通过 GLib 和 systemd 启动。路径必须为绝对路径；Linux 对含 `=` 的路径返回
`UnsupportedExecutablePath`，参数中的 `=` 不受影响。升级后再次调用 `enable()`，
重新生成已有条目。旧版 systemd 生成器存在反斜杠转义处理限制，包括参数中的 `$`
和反引号；任意参数的支持程度取决于消费者。

**剪贴板访问**

剪贴板扩展提供异步文本读写命令。直接使用 `proton_clipboard` 时，同样需要在异步上下文调用 `read_text()` 和 `write_text(text)`。读取返回 `Result[String?, String]`，写入返回 `Result[Unit, String]`。操作失败返回 `Err(String)`；取消继续传播，不会转换成操作错误。

Windows 使用原生剪贴板，macOS 使用 `NSPasteboard`。Linux 需要 `wl-clipboard`、`xclip` 或 `xsel`，管道读写和进程等待会让出执行权。取消会停止并回收被调用的工具；写入成功后保留供后续粘贴使用的后台剪贴板所有者进程。

**Shell 操作**

shell 能力用于打开 URL 或路径、在文件管理器中选中文件，以及将文件移入回收站。macOS 使用系统打开工具和 Finder，Windows 使用 Explorer 和回收站。Linux 打开和回收文件需要 `gio`；选中文件需要 `dbus-send`，以及实现 `org.freedesktop.FileManager1` 的文件管理器。平台支持不代表这些桌面服务必然可用。

直接使用 `proton_shell` 的应用调用异步 `open`、`reveal_item` 和 `trash_item`。它们返回 `Unit`，失败时抛出 `ShellError(operation~, target~, reason~)`。等待外部工具时会让出执行权；取消任务会终止并回收工具进程。打开成功表示平台接受了请求，不代表目标应用已经启动完成。`beep()` 保留同步 `Result` 接口。

**防止系统休眠**

keep-awake 扩展的 `acquire`、`release` 和 `status` 命令管理由应用拥有的 guard。
`acquire` 只在取得休眠抑制后成功，`release` 等待清理完成；并发的获取和释放请求
按顺序执行。Linux 需要 `systemd-inhibit` 和 logind：辅助进程存活不代表获取成功，
辅助进程退出后状态会变为 inactive。

在宿主侧执行需要保护的工作时，将 `moonbit-community/proton_keepawake` 导入为
`@keepawake`，使用异步作用域：

```moonbit
@keepawake.with_keepawake(
  () => export_files(),
  reason="Exporting files",
  scope=@keepawake.Scope::PreventSystemSleep,
)
```

回调只在取得保护后开始。返回、抛错或取消都会释放保护；Linux 辅助进程意外退出时，
作用域报错并取消回调。需要手动管理时，向异步 `acquire(tasks, reason=...)` 传入
现有 `TaskGroup`，通过异步 `keep_guard.release()` 提前释放。任务组结束也会释放
其 guard；保留 guard 引用不会延长保护期限。`active()` 查询当前状态。
启动和清理等待不会阻塞事件循环；需要期限时使用 `@async.with_timeout`。

Windows 使用线程级电源要求，获取和释放必须位于同一 OS 线程。macOS 使用电源断言。
Linux 的显示休眠 scope 对应 logind 的 idle 抑制，不能保证阻止所有 compositor
独立实施的显示器熄屏策略。

**电源与屏幕监听**

扩展通过 `watch_status()` 报告状态：启动前或清理后为 `Stopped`，原生注册完成后为 `Watching`，失败时为 `Unavailable(reason)`。电源监听在异步注册期间还会报告 `Starting`。查询命令独立于事件监听；查询成功不会清除监听错误，也不会重新启动监听。屏幕拓扑事件携带受影响显示器的快照，移除显示器时携带移除前的快照。

Windows 屏幕监听无需可见的应用窗口即可接收显示器分辨率变化通知。电源来源事件区分交流电与内置电池，UPS 和未知来源均不产生这两类事件。空闲查询返回调用会话的整秒数，按最后输入计数器的 2^32 毫秒周期（约 49.7 天）取模。

直接使用 `proton_power_monitor` 时，`PowerMonitor.with_watching(callback)` 在回调作用域内拥有监听。异步回调只在注册成功后开始；回调返回、抛错或作用域被取消时，停止监听并等待清理。调用 `destroy()` 前必须结束监听作用域；同一个 monitor 的第二个并发作用域会立即失败。

Linux 电源监听需要 GIO 和系统总线。连接、认证和订阅均可取消，共享五秒的启动期限。总线断开会使作用域失败并取消回调。可以用新的作用域重试，但不会自动重连。Proton 扩展在应用任务中拥有该作用域，并通过 `Unavailable(reason)` 报告失败。

**宿主网络与子进程**

net 扩展在宿主执行 HTTP 请求，返回状态、响应头及 UTF-8 文本；它不等于浏览器 fetch，不共享浏览器 cookie jar，也不自动跟随重定向。二进制数据不是该文本响应接口的无损用途。process 扩展创建的进程属于扩展应用生命周期，wait 回收句柄，kill 后仍需 wait，应用退出会取消并回收剩余子进程。

下载二进制文件时，MoonBit 后端可以调用 `moonbit-community/proton_ext/net` 中的
`download`（这里将包导入为 `@net`）：

```moonbit
@net.download(
  url,
  destination,
  headers={ "Authorization": "Bearer \{token}" },
)
```

这个仅供后端调用的函数将 HTTP(S) GET 响应流写入目标目录中的临时文件，完成后才提交到指定路径。
父目录必须存在；默认保留已有文件，只有 `overwrite=true` 才允许替换。
目标路径必须以文件名结尾。HTTP 请求开始前检查原始父目录。POSIX 通过文件系统解析，
保留 `符号链接/..` 的遍历含义；Windows 解析目录联接，并保留扩展路径的语义。最终文件名若为符号链接，只有显式覆盖才会替换链接本身，
不会修改其目标文件。
只接受 HTTP 200，不自动跟随重定向，不支持部分下载。
从 0.10.1 起，下载默认接受 gzip 和 identity。gzip 响应会流式解压后写入文件，调用者自定义
`Accept-Encoding` 时也一样。先前发布的版本要求服务端返回未编码的内容。
失败抛出 `DownloadError`；取消调用任务会结束下载并清理临时文件。
最终移动一旦开始，就会在不可取消的区间完成；已提交的目标文件不会被取消清理删除。

可选的同步 `on_progress` 回调接收 `received_bytes` 和 `total_bytes : Int64?`。
gzip 响应、分块响应和以连接关闭定界的响应不提供总大小。字节进度达到总量不代表保存成功，必须等待函数正常返回。
它不发送浏览器下载事件。应用可以在自己的命令中调用它，将 token 和目标路径授权留在后端；
`net.capability()` 不会因此获得文件写入权限。取消和超时使用现有异步任务机制及 `@async.with_timeout`。

完整扩展清单及各范围类型见[扩展 API](https://github.com/moonbit-community/proton/blob/f621e8ce2a37d2723fab051c6f4c36aa5387f474/extensions/pkg.generated.mbti)。访问某个 API 前分别确认：目标授权、操作系统授权、平台后端支持。

## 宿主回调契约

`on_*` 方法追加观察者。`set_before_quit_handler`、`set_will_quit_handler`、
`set_certificate_error_handler`、`set_media_permission_handler` 和
`set_download_handler` 各自替换唯一的决策处理器。框架等待异步决策结果；异步通知
不会阻止原操作继续，挂起期间可以与后续通知重叠，不保证完成顺序。
这些回调均为 `noraise`，应在回调内部处理可预期的操作失败。保存句柄不会延长原生对象寿命。

**观察通知**

所有观察回调返回 `Unit`，不能抛错。重复调用 `on_*` 可以注册多个观察者。

| 方法 | 回调参数 | 执行方式 |
| --- | --- | --- |
| `on_session_created` | `ApplicationSession` | 同步；应用 setup 之前 |
| `on_window_created` | `WindowHandle` | 同步；实例已创建，浏览器未必就绪 |
| `on_web_contents_created` | `WebContentsHandle` | 同步；主页面或子视图实例已创建 |
| `on_quit` | `ApplicationContext`、退出码 | 同步；退出已提交，运行时销毁之前 |
| `on_window_event` | `WindowHandle`、`WindowEvent` | 异步 |
| `on_web_contents_event` | `WebContentsHandle`、`WebContentsEvent` | 异步 |
| `on_render_process_gone` | `WebContentsHandle`、`RenderProcessGoneDetails` | 异步；主页面和子视图均可接收，不需要额外的事件订阅 |
| `on_download_event` | `WebContentsHandle`、`DownloadEvent` | 异步 |
| `on_launch_input` | `ApplicationContext`、`RuntimeLaunchInput` | 异步 |
| `on_system_appearance_change` | `SystemAppearance` | 异步 |
| `on_thumbar_button_click` | `WindowHandle`、按钮 ID | 异步 |
| `on_update_available` | `PendingUpdate` | 异步 |

**决策处理器**

| 注册入口／字段 | 返回值 | 默认行为 |
| --- | --- | --- |
| `App.set_before_quit_handler` | `ApplicationQuitDecision` | 允许退出 |
| `App.set_will_quit_handler` | `ApplicationQuitDecision` | 允许退出 |
| `App.set_certificate_error_handler` | `BrowserPermissionDecision` | 拒绝 |
| `App.set_media_permission_handler` | `BrowserPermissionDecision` | 拒绝 |
| `App.set_download_handler` | `DownloadDecision` | 拒绝 |
| `WindowConfig.close_handler` | `WindowCloseDecision` | 允许关闭 |
| `WebContentsPolicy.navigation_handler` | `NavigationDecision` | 允许导航 |
| `WebContentsPolicy.new_window_handler` | `NewWindowDecision` | 拒绝新浏览上下文 |

除导航外，决策回调均为异步且 `noraise`；导航回调为同步且 `noraise`。上下文或 contents 参数标识请求所属对象，并不延长其有效期。

创建通知（`on_session_created`、`on_window_created`、`on_web_contents_created`）
和最终 `on_quit` 通知按注册顺序同步执行，不是异步初始化或清理钩子。
创建不代表页面就绪，也不保证早于首次导航；需要等待的初始化与配套清理由
`setup` 和 `setup_window` 承担，并通过 `context.add_cleanup` 注册清理。

`WebContentsPolicy(navigation_handler?=..., new_window_handler?=...)` 属于具体页面。
窗口主页面通过 `WindowConfig.web_contents_policy` 配置；子视图通过
`ViewConfig.web_contents_policy` 配置，包括运行时添加的视图。策略在首次加载前安装，
子视图不继承父窗口的处理器；需要共用时显式复用策略值。默认允许导航、拒绝新浏览上下文。

`navigation_handler` 是同步函数，不能挂起或抛错。它在原导航继续前返回
`NavigationDecision::Allow` 或 `Deny`，仅处理主 frame 的文档导航，包括首次加载、跨域请求和被拦截的
`blob:` 导航；iframe 导航不经过此处理器。处理器在 UI 线程执行，应尽快返回。同文档的 hash 导航、
`history.pushState` 和子资源加载不经过此拦截。需要异步确认时，先等待确认完成，再调用
`contents.load_url(url)`。`new_window_handler` 仍是异步函数。

`NewWindowRequest.disposition` 表示页面或用户要求在哪里打开新的浏览上下文，
沿用 Chromium 的打开方式（即 Electron 的 `disposition`）：

| `NewWindowDisposition` | 常见来源 |
| --- | --- |
| `ForegroundTab` | 普通点击 `target="_blank"` 链接；不带窗口特性的 `window.open` |
| `BackgroundTab` | 中键点击，或 Cmd（macOS）／Ctrl 点击链接 |
| `Window` | Shift 点击链接 |
| `Popup` | 带尺寸等窗口特性的 `window.open` |
| `Other` | 当前版本未命名的打开方式 |

可以根据 `disposition` 为不同的打开方式选择处理策略。链接和脚本可能请求相同的打开方式。
例如，在 macOS 上，按住 Cmd 点击链接，或按住 Cmd 点击在处理函数中调用
`window.open(url, "_blank", "width=600")` 的按钮，都可能得到 `BackgroundTab`，
且 `user_gesture == true`。

```moonbit
let policy = @proton.WebContentsPolicy(navigation_handler=fn(_contents, request) {
  if request.url.has_prefix("https://proton.localhost/") ||
    request.url.has_prefix("https://example.com/") {
    @proton.NavigationDecision::Allow
  } else {
    @proton.NavigationDecision::Deny
  }
})
let app = @proton.App(@proton.WindowConfig(
  "Restricted page",
  @proton.AppEntry::Html("<a href='https://example.com/'>Open example</a>"),
  web_contents_policy=policy,
))..config(@proton.load_config())
```

子视图通过 `ViewConfig(..., web_contents_policy=policy)` 使用同样的策略。窗口进入清理后直接拒绝导航，不再调用策略处理器；不要通过保留处理器继续使用正在释放的窗口资源。

`WindowConfig.close_handler` 属于具体窗口，也参与应用退出流程；未配置时允许关闭。
证书、媒体权限和下载决策作用于唯一的应用会话，默认拒绝，不存在覆盖专用处理器的通用权限入口。
对象关闭或失效时取消相应的待决任务；强制退出覆盖可取消的关闭和退出决策。

## 浏览器会话

浏览器会话保存 Cookie、缓存、认证状态和 Web storage。窗口创建前即可通过 `ApplicationContext.session()` 获取句柄，也可通过任意 `WebContentsHandle.session()` 获取。两者访问同一个应用会话。页面关闭不使会话失效，清理共享数据也会影响使用该 profile 的其它页面。

**启动配置**

App.session_partition(name) 选择应用 sessionData 目录下的持久 profile。这是应用启动配置，不是每窗口独立的无痕开关；运行时中的窗口使用该配置的 profile。保持应用 identifier 和 partition 稳定才能跨启动保留数据。

启动时，Proton 会清除持久化配置中 Chromium 保存的窗口和标签页恢复记录。应用可以自行重新打开窗口，Cookie 和站点存储会保留。

App.proxy(server, bypass?) 配置 Chromium 启动级代理，运行中不能修改。它控制浏览器流量，不会自动配置宿主内每一个 MoonBit 网络库。

on_session_created 在应用启动钩子创建窗口前提供 partition 和解析后的数据路径。打包资源与浏览器 profile 是不同目录，不应将可写 profile 放入应用 bundle。

**操作**

| API | 效果 |
| --- | --- |
| get_cookies | 异步读取匹配的 Cookie，可选择 URL 及是否包括 HttpOnly |
| set_cookie | 以 URL、名称、值及可选 domain/path/安全属性设置 Cookie |
| delete_cookies、flush_cookies | 删除选定 Cookie，或将持久 Cookie 存储刷盘 |
| clear_cache、clear_storage_data | 清缓存或选定类型的 Web storage |
| clear_auth_cache | 清除 HTTP 认证缓存 |
| clear_certificate_exceptions | 清除证书例外状态 |
| close_all_connections | 关闭会话连接 |

操作要求应用运行时存活，不要求页面存活；错误类型为 `SessionError`。`KeepRunning` 无窗口期间仍可使用句柄；应用退出会唤醒待完成的 Cookie 查询并使保留的会话句柄失效。并发 Cookie 查询相互独立。清理浏览器存储不会删除应用自己管理的文件，也不等于完成业务登出；后端凭据和 UI 状态需单独处理。

完整属性及 StorageDataKind 变体见[API 参考](https://github.com/moonbit-community/proton/blob/f621e8ce2a37d2723fab051c6f4c36aa5387f474/proton/pkg.generated.mbti)。

## 应用更新

应用更新替换分发中的应用，不更新开发 CLI 或 Mooncakes 依赖。运行前通过 App.update_channel(endpoint, public_keys, check_on_launch?, freshness_days?) 配置。

**更新渠道与检查**

endpoint 必须是 HTTPS，至少配置一个受信任的 2048 位或更长的 RSA 公钥。默认开启自动检查，manifest 新鲜度默认为 30 天且必须为正数。传入 PEM 公钥文本（`PUBLIC KEY` 或 `RSA PUBLIC KEY`），不是文件路径。运行时负责解析 PEM 并校验 RSA 公钥，不接受私钥或证书。公钥数组可在密钥轮换时容纳多个受信任的签名公钥。

自动检查在启动成功后进行，失败写入日志而不使应用启动失败。显式检查使用 ApplicationContext.check_for_update()，处理结果与异常。NotConfigured 与 UpToDate 不同；应用结束后，保留的上下文不再拥有活动更新渠道。

PendingUpdate 表示 manifest 已通过信任、新鲜度和版本检查。它提供 version、size 和可选 notes URL，此时尚未下载产物。

**下载与安装**

`PendingUpdate.download()` 将产物写入私有暂存区域，并校验大小、摘要和签名。所有平台上都不会替换应用文件或退出。相同版本的下载已准备好时，重复调用不会再次下载。

元数据、签名和产物下载最多跟随五次重定向，支持相对地址，所有目标必须保持 HTTPS。manifest 和独立签名响应各有 1 MiB 上限；产物正文流式写入暂存文件，不受这个元数据上限限制。已认证 manifest 中正的 `Int64` 大小是预期字节数；`Content-Length` 不匹配、正文不足或超量都会使下载失败。自更新产物在 macOS 必须为应用 ZIP，Windows 为 NSIS 安装器，Linux 为 AppImage；DMG 仍可用于手动安装。

manifest 的 `size` 必须使用 JSON 整数记法，范围为 `1`–`9223372036854775807`。`size` 和 `schema_version` 均拒绝小数及指数记法，即使其数值恰好为整数。解析保留原始数字文本，不经浮点数舍入。直接使用 `proton_updater` 时，应将原始文档传给 `Manifest::parse(text)`，不接受预先解析的 `Json`。单独解析不会验证 manifest 签名。

下载完成后，在用户选择应用更新时调用 `ApplicationContext.quit_and_install()`：

```moonbit
match context.check_for_update() {
  Available(update) => {
    update.download()
    context.quit_and_install()
  }
  UpToDate | NotConfigured => ()
}
```

请求遵循[退出生命周期](#应用生命周期)。拒绝退出会取消本次安装请求，保留下载结果供稍后重试。退出获准后，Proton 先关闭运行时并完成清理，再开始安装。如果启用了单实例模式，替换期间仍保留独占权。Windows 在旧进程退出前将独占权交给 NSIS 安装器，由安装器在安装完成后释放；macOS 和 Linux 持锁替换应用产物，完成后释放锁并启动新版。交接成功后旧进程终止，退出码为零时也不会继续执行 `App::run()` 后的代码。

方法返回仅表示请求被接受，不代表新版已经启动成功。没有下载结果，或存在冲突的退出、重启请求时立即报错；后续安装或启动失败由 `App::run()` 报告。强制 `exit()` 会覆盖待执行的更新请求。更新退出请求待处理时，不允许主动释放已有的单实例锁；已释放所配置单实例锁的应用不能请求安装。普通退出丢弃下载结果而不安装；应用清理失败也不会开始安装。旧的受管理更新产物在新版成功启动后清理。

**发布者责任**

应用 identifier 保持稳定，每次发布更新都提升 `package.version`。版本使用三个无前导零的非负 `Int32` 分量（`major.minor.patch`），按数值比较，不支持预发布或构建后缀；同版本重新构建不视为更新。[CLI package](../command-line-interface/commands.md#package) 的更新元数据选项指定产物位置和发布时间，manifest 使用应用打包版本。

manifest 中每个平台的 `url` 都必须是格式合法的 HTTPS URI（主机名非空、可选端口范围为 `1`–`65535`、百分号转义为合法的 `%XX`，不得包含原始空格或非 ASCII 字符）；任一平台条目的 URL 格式错误都会导致整个 manifest 被拒绝。CLI 生成元数据时会自动对文件名做百分号编码；手动维护的 manifest 若文件名包含空格或非 ASCII 字符，需对文件名进行百分号编码并重新签署 manifest。

Schema 3 替代原先依赖 revision 的 schema 2：已有客户端继续使用旧端点，需要手动升级或专门准备的过渡版本，才能迁移到独立的 schema 3 端点。

在 Proton 之外生成签名密钥并导出标准 PEM 公钥：

```sh
openssl genrsa -out updater-private.pem 2048
openssl pkey -in updater-private.pem -pubout -out updater-public.pem
```

将 `updater-public.pem` 的内容嵌入应用，以字符串传给 `App.update_channel`。`updater-private.pem` 只留在签名环境中，不得随应用打包。Proton 不生成密钥、不签署发布文件，也不托管更新端点。系统签名／公证与更新器签名验证承担不同检查，配置其中一项不会自动配置另一项。

## 进程控制与指标

进程控制决定哪个应用实例拥有运行时，以及后续启动如何将请求传给它。窗口是否可见、Chromium 任务的资源用量属于不同的状态，应分别查询。

**单实例所有权**

App.single_instance() 按应用身份选择一个持有进程。后续实例转发 URL、文档或 reopen 激活，主实例事件循环接受后返回；接受不代表异步激活处理器已经完成。转发有五秒期限，失败不会终止主实例，也不会另起一个持有者。

ApplicationContext.has_single_instance_lock() 查询所有权，release_single_instance_lock() 在运行期间释放锁。释放不终止进程；应用应明确决定是否允许另一个进程成为持有者。激活处理需要同时考虑初次启动和后续转发。

**应用状态与窗口状态**

应用的 focus、hide/show、active/hidden 查询及 readiness 描述整个应用；窗口句柄控制一个窗口。隐藏窗口仍然存活，KeepRunning 应用也能在没有窗口时继续运行。后台应用必须提供明确的退出入口。

`ApplicationContext.focus(steal=...)` 在 macOS 激活应用，`steal` 决定是否允许替换另一个前台应用；在 Windows 和 Linux 聚焦第一个可见窗口。应用级 `hide`、`show`、`is_active` 和 `is_hidden` 仅适用于 macOS，其它平台抛出 `AppControlError::UnsupportedPlatform`。`@proton.is_ready()` 报告应用就绪状态。

CEF 通过 `on_render_process_gone` 报告 renderer 终止，但不提供同等的其它子进程退出通知，因此不支持 Electron 的 `child-process-gone`。浏览器操作映射及其它不支持的 Electron 对应项见[页面控制参考](https://github.com/moonbit-community/proton/blob/f621e8ce2a37d2723fab051c6f4c36aa5387f474/proton/README.md#page-history-and-inserted-css)。

**Dock 与应用徽章**

这些操作属于有效的 `ApplicationContext`，不属于某个窗口。参数无效或原生操作失败时，处理 `AppControlError`。

| API | macOS | Windows／Linux |
| --- | --- | --- |
| `set_badge_count(count) -> Bool` | 设置数字 Dock 徽章并返回 `true`；零清除徽章 | 返回 `false`，不设置徽章 |
| `badge_count() -> Int32` | 返回最近一次通过 `set_badge_count` 设置的数量 | 返回零 |
| `dock_set_badge(text)`／`dock_badge()` | 设置／读取任意 Dock 徽章文本；空文本清除徽章 | 抛出 `UnsupportedPlatform` |
| `dock_bounce(kind=Informational) -> Int32` | 请求 Dock 提醒并返回取消 ID | 抛出 `UnsupportedPlatform` |
| `dock_cancel_bounce(request_id)` | 取消对应的提醒请求 | 抛出 `UnsupportedPlatform` |

徽章数量不能为负数。`DockBounceType::Informational` 跳动一次，`Critical` 持续到应用激活或请求取消；应用已经激活时 AppKit 忽略提醒。数字读取返回 Proton 保存的数量，不查询 `dock_set_badge` 写入的任意文本。这组应用 API 与 Windows 窗口任务栏的 `set_overlay_icon` 不同。

**任务指标**

ApplicationContext.task_metrics() 返回 Chromium task 的 AppTaskMetric 列表。renderer 和多个 worker 可以共享进程。task id 标识任务；多个条目的 process_cpu_percent 和 process_memory_bytes 可能完全相同，因为它们属于同一个进程。不能将各行相加作为进程或应用总用量。

采样间隔尚未完成时 CPU 为零，100% 表示一个核心满载；内存测量前为 -1，不是零字节。这些观测不赋予应用对进程的所有权，不应借此绕过 Proton 生命周期单独杀死子进程程序。

## API 参考

- [应用 API](https://github.com/moonbit-community/proton/blob/f621e8ce2a37d2723fab051c6f4c36aa5387f474/proton/pkg.generated.mbti)
- [扩展 API](https://github.com/moonbit-community/proton/blob/f621e8ce2a37d2723fab051c6f4c36aa5387f474/extensions/pkg.generated.mbti)
- [类型化契约](https://github.com/moonbit-community/proton/blob/f621e8ce2a37d2723fab051c6f4c36aa5387f474/contract/pkg.generated.mbti)
- [前端客户端](https://github.com/moonbit-community/proton/blob/f621e8ce2a37d2723fab051c6f4c36aa5387f474/client/pkg.generated.mbti)
- [Rabbita 集成](https://github.com/moonbit-community/proton/blob/f621e8ce2a37d2723fab051c6f4c36aa5387f474/rabbita/pkg.generated.mbti)
