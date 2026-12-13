# Companion Console — UI 规格与对接契约(定稿 v1.0)

USB 首发范围见 [V1 交付任务书](../../../docs/product/TASKS-IN-PROGRESS.md)。
真实网关版本提供 PIN 登录、设备状态、单帧照片和账号设置。本文保留后续界面与接口设计。

来源:可交互原型 `interactive-v13.html`(布局/交互)+ `interactive-v14.html`(二维情绪)+ 本文档。
视觉语言:黏土软萌(Claymorphism,粉彩浅色为主,深色跟随系统)。本文是 App 实现与固件对接的唯一依据;与旧文档冲突时以本文为准。

## 1. 导航与屏幕

- 底部导航固定,五槽:`首页 | 对话 | [扫码] | 媒体 | 管理`。中央为**扫码图标**(扫 U5 登录页二维码,让 U5 UI 以当前人员身份登录;方向不可反)。导航栏固定底部,内容区独立滚动,**任何内容不得挤出导航栏**。
- **S0 登录**(未连接时全屏):标题「控制台」;密码输入(4 位数字)+ 登录;辅助方式:人脸识别 / 声纹识别(设备侧识别后签发会话);**屏幕最底部水平居中放指纹大按钮**(解锁本机已存密码)。无角色选择、无扫码、无昵称。
- **S1 首页**(一屏放下,不滚动):标题「控制台」+ SAFE_IDLE 等安全令牌;表情卡(脸 + 「今日 · <情绪词>」+ 一句话,**点击打开每日心情面板**);连接卡(Wi-Fi 行、蓝牙行,**标签定宽对齐、开关与标签成组、真实连接状态靠右**;下方 S3 网络 / U5 链路 / ESP-12F 三格);模块网格 2×2+通宽:温度仪表、湿度仪表(弧形+指针,数值变化弹性动画)、电量分段条、ToF 接近条(近/中/远)、MPU6050 姿态(水平气泡 X/Y + Z 偏航,通宽);快捷区三键:**看一眼 / STOP / 说句话**。STOP 通栏样式但位于快捷区内,任何身份永不禁用。
- **S2 对话**:消息列表 + 输入行;回复带来源标注(ONLINE-AI / OFFLINE-LOCAL)与稳定令牌;发送走 `POST /api/v1/chat` + 轮询。
- **S3 媒体**(标题「媒体」):取景框(进入=待机,不自动开播);按钮「开始/停止实时画面」(运行中=红色)、「单帧照片」;相册(上限 20)。实时画面契约见 §5。
- **S4 管理**:管理员=两个标签(人员与权限 / 设置·审计);授权人员=仅「设置·审计」(无人员标签);底部「退出账号」。
- **详情面板**(ModalBottomSheet,上滑进入):温度/湿度/电量/ToF/MPU6050 五个模块详情 + 每日心情 + 心情周报 + 成员详情 + 添加向导。全部滚动区使用 4px 细滚动条,停止滚动 ~0.9s 自动隐藏;禁止横向滚动。

## 2. 登录与权限(密码决定身份与全部权限)

- 密码:4 位数字,管理员添加人员时自动生成,**同一密码登录 App 与 U5 UI**;人员详情可重置;删除人员=密码+生物模板失效(epoch)+ 审计。
- 人员只有一种类型:**授权人员**;区分仅在于有效期(永久 / 定时,到期自动失效)。**管理员只有机主本人**,不可被添加。
- 授权人员管理页=设置·审计(生物登记、扫 U5、闹钟、审计、退出),**无人员与权限标签**,不能添加新人员。
- **权限矩阵(8 项,密码携带的完整能力集)**:

| 权限键 | 含义 | 未授予时 UI |
|---|---|---|
| chat | 文字对话 | 对话输入区禁用 |
| photo | 拍照与实时画面 | 看一眼/实时/单帧禁用 |
| voice | 语音控制 | (预留,语音任务) |
| motion | 运动意图(STOP 之外) | (预留) |
| network | Wi-Fi/蓝牙开关 | 两个开关禁用(状态仍显示) |
| scan | 扫码登录 U5 | 扫码入口禁用,触发显示 PERMISSION_DENIED |
| policy | 行为策略(活跃值·静音时段) | 两卡禁用 |
| alarm | 闹钟与提醒 | 闹钟卡禁用 |

- **STOP 不受权限约束**,任何身份任何屏幕可用。管理员隐含全部权限。

## 3. 数据契约(现有 S3 LAN HTTP 运行时)

- `GET /api/v1/status` → 六字段:`s3Network / u5Link / esp12fNetwork / camera / microphone / mobility`(令牌原样显示)。camera/microphone:`AVAILABLE|PRIVACY_DISABLED|UNKNOWN`;mobility 恒 `MOBILITY_NOT_INSTALLED`。
- `GET /api/v1/environment` → `state=AVAILABLE` 时含 `temperatureMilliC / humidityMilliPercent`。
- `POST /api/v1/session {role}` → 设计中的登录路由;真实设备未绑定签发源前如实显示 `AUTH_REQUIRED`。
- `POST /api/v1/chat` + `GET /api/v1/chat?requestId=` → 文本对话(提交+轮询,≤30 次/500ms)。
- `GET /api/v1/photo?requestId=` → `image/jpeg` 或错误 JSON;管理员 5 分钟限速。
- `GET /api/v1/video?requestId=&fps=&frames=` → 正数帧数为有界 MJPEG(≤5fps/≤30 帧/≤6s)。管理员使用 `frames=0` 开启实时会话，App 默认 2fps，由设备会话有效期、隐私与资源状态约束；停止、离开媒体页或进入后台时关闭连接。2026-12-10 已接通客户端并通过真实 HTTP 回归，手机与设备实测仍待验收。
- `POST /api/v1/intent {payload:{intent:"STOP"}}` → 唯一 admitted 意图,任何身份可用。
- 稳定令牌集(原样显示):`OK, AUTH_REQUIRED, PRIVACY_DISABLED, PRIVACY_UNKNOWN, ROLE_REJECTED, RATE_LIMITED, RESOURCE_BUSY, OFFLINE, INVALID_REQUEST, CAPTURE_FAILED, CAMERA_PROVIDER_UNAVAILABLE, DUPLICATE_REQUEST, NOT_AVAILABLE, STALE, HOME_NOT_CONFIGURED, MOBILITY_NOT_INSTALLED, QUEUED, PENDING, COMPLETED, REJECTED, ACCEPTED, AVAILABLE, ONLINE, OFFLINE, DEGRADED`。

## 4. 情绪模型(21 官方情绪 + V/A 映射)

小智每轮回复可携带独立消息 `{"type":"llm","text":"😊","emotion":"<keyword>"}`(TTS 跳过表情字符)。官方 21 关键词与 V/A 契约坐标(V:−1000~1000,A:0~1000;坐标为建议值,可在对接时校准):

| keyword | 中文 | V | A | | keyword | 中文 | V | A |
|---|---|---|---|---|---|---|---|---|
| neutral | 平静 | 0 | 200 | | thinking | 思考 | 50 | 400 |
| happy | 开心 | 600 | 400 | | winking | 眨眼 | 500 | 500 |
| laughing | 大笑 | 700 | 750 | | cool | 酷 | 300 | 250 |
| funny | 搞笑 | 600 | 600 | | relaxed | 放松 | 400 | 100 |
| sad | 难过 | −600 | 200 | | delicious | 美味 | 650 | 300 |
| angry | 生气 | −700 | 800 | | kissy | 亲亲 | 800 | 450 |
| crying | 哭泣 | −800 | 500 | | confident | 自信 | 500 | 450 |
| loving | 喜爱 | 800 | 350 | | sleepy | 困倦 | −100 | 80 |
| embarrassed | 尴尬 | −200 | 600 | | silly | 傻气 | 350 | 550 |
| surprised | 惊讶 | 100 | 850 | | confused | 困惑 | −150 | 450 |
| shocked | 震惊 | −100 | 950 | | | | | |

- 连续层:U5 确定性情绪状态机输出融合 V/A/C(三源加权、最新录取、衰减);产品不使用 TinyML 分类器。
- 展示:情绪四象限盘(X=V,Y=A;右上兴奋/左上紧张/右下平静/左下低落)+ 情绪词(由 V×A 映射)+ 来自 U5 确定性状态机的交互状态。
- 周报:每日效价柱 + 唤醒度折线 + 当日情绪词 + 统计(对话句数/互动天数/峰值日)+ 关系变化(NEW/KNOWN/TRUSTED)。

## 5. 固件任务清单(全部标注 AWAITING API,App 端已留位)

1. 会话签发源(密码校验 + 人脸/声纹双因子),替代当前恒 `AUTH_REQUIRED` 的 session 路由;
2. 人员/权限/密码管理 API(增删改、重置、epoch 失效);
3. `/status` 扩展:安全态、电量、ToF、IMU、情绪/关系投影(需 U5→S3 遥测通路);
4. 实时长视频会话已接通(管理员 `frames=0`，每帧隐私校验、调度槽长占)；剩余手机与设备端到端验收;
5. Wi-Fi/蓝牙无线开关控制;
6. U5 登录页二维码(一次性配对令牌)+ 扫码登录 U5;
7. 小智 `llm.emotion` 解析透传(→ 情感通道 + LAN);
8. 闹钟/提醒调度与 TTS 播报(可越过静音时段);
9. mDNS 服务广播(设备发现)。

## 6. Mock 行为(隔离期默认)

`MockGateway` 实现全部界面契约:密码 `8888`=管理员、`1234`=授权人员(演示账号);心情/周报/趋势为合成数据,**界面以「模拟演示」标注**,不作为设备证据;媒体页实时画面在 Mock 下为演示态(取景框+计数),不产出媒体文件。`LanHttpGateway` 对 §5 未落地的操作返回 `AWAITING_API`。

## 7. 动效

仪表弧线与指针:数值变化弹性过渡(spring);表情眨眼循环(双眼同步);列表入场 stagger;底部面板上滑;滚动条 4px 细条、停止 ~0.9s 自动隐藏;`prefers-reduced-motion` 直出终态。触控目标 ≥44px;对比 ≥4.5:1;令牌一律等宽字体原样显示。
