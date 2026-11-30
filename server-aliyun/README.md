# 阿里云部署

使用阿里云函数计算 FC 的 Web 函数运行后端，使用私有 OSS Bucket 保存播放状态和歌词缓存。接口与桌面程序现有的服务地址兼容，无需另购 ECS。

## 申请与费用

1. 打开 [函数计算产品页](https://www.aliyun.com/product/fc)，选择“免费试用”。登录、完成实名认证，并在账号页面确认是否可以领取试用额度。
2. FC 与 OSS 分别计费。免费试用的领取资格、额度、期限以账号页面为准；不能把免费开通理解为永久免费使用。
3. 先在费用中心设置预算提醒。最小实例数设为 0，不创建 NAS、NAT 网关或常驻实例；这些不是本项目的依赖。
4. 状态上传和网页轮询会产生请求量。每天持续运行 8 小时、每 3 秒轮询一次，单个网页约发起 9600 次 `/state` 请求；播放中且有歌曲编号时，每次读取通常对应 3 次 OSS GET（读取状态、歌词缓存、再次确认当前歌曲）；停止时通常为 1 次，上传另计。未使用远程展示时，只用本地悬浮歌词/OBS 无需部署本后端。

## 创建 OSS

1. 进入 [OSS 控制台](https://oss.console.aliyun.com/)，创建 Bucket，名称自行填写并记录。
2. 地域与 FC 一致。例如中国香港对应 `oss-cn-hongkong`，杭州对应 `oss-cn-hangzhou`。
3. 存储类型选“标准存储”，读写权限选“私有”。保留“阻止公共访问”，不启用静态网站托管、跨域访问或版本控制。
4. 可为 `wyytracker/lyrics/` 设置 7 天后删除的生命周期规则，限制歌词缓存积累。不要将 Bucket 改为公共读。

## 创建函数角色

1. 进入 [RAM 控制台](https://ram.console.aliyun.com/)，创建自定义权限策略，使用同目录 `ram-policy.json` 的内容，把 `YOUR_BUCKET_NAME` 换成刚建的 Bucket 名称。
2. 创建 RAM 角色，可信主体类型选“云服务”，信任主体选“函数计算 / FC”。
3. 给角色授予上面的自定义策略，然后在函数的“权限 / 函数角色”里绑定这个角色。
4. 角色仅允许访问指定 Bucket 的 `wyytracker/` 目录。后端使用阿里云凭证 SDK 读取函数角色的临时凭证，不需要把账号 AccessKey 填进桌面软件或上传包。

## 上传代码并创建 Web 函数

本项目已生成 `build/aliyun-fc.zip`。后续改动源码后，可在 `server-aliyun` 目录运行 `./prepare-deploy.ps1` 重新生成。ZIP 根目录必须直接包含 `server.mjs`、`backend.mjs`、`package.json`、`package-lock.json` 和 `node_modules/`。

1. 进入 [函数计算控制台](https://fc.console.aliyun.com/)，选择与 Bucket 相同的地域，创建 **Web 函数**，不要选择把 HTTP 请求转换为 event 的内置事件函数。
2. 使用“自定义运行时”，选择提供 **Node.js 20 或更高版本** 的语言环境 / Node.js 示例。若页面通过官方公共层提供 Node.js，挂载对应 Node.js 20/22 层后再使用该环境的 `node` 命令。
3. 代码上传方式选“通过 ZIP 包上传”，上传 `aliyun-fc.zip`。
4. 按表填写配置后部署。

| 设置 | 值 |
| --- | --- |
| 启动命令 | `node server.mjs` |
| 监听端口 | `9000` |
| 执行超时 | `30` 秒 |
| 内存 | 先用 `512 MB` |
| 最小实例数 | `0` |
| 最大实例数 | `1` |
| 单实例并发度 | `10` |
| 允许默认网卡访问公网 | 开启，用于获取网易云歌词 |
| 函数角色 | 上一步创建的 RAM 角色 |
| NAS / OSS 文件系统挂载 | 不需要；后端通过 SDK 访问 OSS |

这是面向个人测试的单实例部署。多个客户端应使用不同设备标识，同一设备只运行一个上传端；暂不扩大最大实例数，以保持同一设备的写入顺序。

## 环境变量

在函数的“配置 → 环境变量”添加：

| 名称 | 值 |
| --- | --- |
| `OSS_BUCKET` | 刚建的 Bucket 名称 |
| `OSS_REGION` | 例如 `oss-cn-hongkong` 或 `oss-cn-hangzhou` |
| `OSS_INTERNAL` | 先填 `false`；确认 FC 与 OSS 同地域且内网可达后可改为 `true` |
| `AUTH_TOKEN` | 自己生成的随机令牌，至少 24 个字符，建议 64 个十六进制字符 |
| `PORT` | `9000` |

本地有 Node.js 时，可运行 `node -e "console.log(require('crypto').randomBytes(32).toString('hex'))"` 生成令牌。令牌只填云端环境变量和桌面程序“上传令牌”，不要写进公开仓库。

函数角色的临时凭证地址由平台通过 `ALIBABA_CLOUD_CREDENTIALS_URI` 提供，后端会优先使用该地址。不要自行编造这个地址；如果启动日志提示无法获取凭证，检查运行环境、函数角色绑定及官方凭证配置，不要改为使用主账号长期密钥。

## HTTP 访问地址

1. 在函数的触发器 / HTTP 配置中启用公网 HTTP 访问，允许 `GET`、`POST`、`OPTIONS`。
2. 选择“无需认证 / 匿名访问”，由代码校验 `/update` 的 Bearer 上传令牌；不要选择要求阿里云签名的认证方式，桌面程序不发送阿里云签名。
3. 复制控制台给出的 **HTTPS 公网地址**。浏览器打开 `地址/health`，成功应返回 `{"ok":true}`。
4. 默认域名的用途、有效期、访问限制以控制台提示为准；出现“仅调试”“仅下载”或过期提示时，绑定自定义域名并配置 HTTPS。中国内地地域的自定义域名通常需要备案；香港地域无需中国内地 ICP 备案，但不能据此保证默认域名长期可用。
5. 本后端的 `/state` 是公开读取接口，与现有后端行为一致；HTTP 匿名访问不代表 OSS Bucket 应当公开。上传令牌只保护 `/update`，设备标识不是读取密码。

## 桌面软件配置

打开“设置与外观 → 云端转发”：

| 字段 | 填写内容 |
| --- | --- |
| 服务地址 | 函数 HTTPS 根地址，不附加 `/update`、`/state` 或查询参数 |
| 上传令牌 | 与云端 `AUTH_TOKEN` 完全一致 |
| 设备标识 | 例如 `desktop-001` |
| 代理地址 | 按本机网络填写；无须代理时确保系统代理也没有错误配置 |

保存后播放网易云，在浏览器访问 `地址/state?device=desktop-001`，应看到歌曲状态与 `lyrics` 数组。首次获取某首歌词可能需要数秒。远程展示页继续使用现有 `overlay.html?worker=服务根地址&device=desktop-001`，网页轮询 `/state`；本后端不提供 `/events` SSE。

## 验证范围

`npm test` 检验令牌、输入限制、CORS、持久化状态、翻译、歌词缓存、换歌期间的过期歌词、并发读取及存储故障。部署包使用锁定依赖构建，并在本地验证 HTTP 启动和接口。没有使用真实阿里云账号创建资源或做云端联调。

官方说明：[创建 Web 函数](https://help.aliyun.com/zh/functioncompute/creating-a-web-function)、[函数角色授权](https://help.aliyun.com/zh/functioncompute/grant-function-compute-permissions-to-access-other-alibaba-cloud-services)、[单实例并发度](https://help.aliyun.com/zh/functioncompute/configure-the-concurrency-of-a-single-instance)。
