<!-- SPDX-License-Identifier: MPL-2.0 -->
# 上车测试指南（0.5.1）

> 这是开发者自签名版本的测试流程。普通用户请在 NBT Manager 手机 App 的 Apps 页安装社区发布版。
> 注意：同一个应用只认第一次安装时的签名密钥。从自签名版换到社区版，需要先卸载自签名版。

> 修改主机软件有变砖风险。请在驻车状态下测试。本应用只向仪表的导航绘图区发送绘图指令，
> 不写编码、不刷固件；退出或关闭设置后会把绘图区清空并还给原厂导航。

0.1.0 已在一台 F30（6WB 仪表）上显示成功：布局 `plane`，缓冲区 221×158，中文方向名、度数和指针都能显示。
0.1.1 把指南针放大，并把状态页改成直接列出仪表各绘图区的尺寸（`Fields:` 行），拍一张状态页就够了。

## 需要的文件

| 文件 | 用途 |
| --- | --- |
| `dist/compass-0.5.1.nbt` | 安装包（已用你的开发者密钥签名） |
| `release/developer-public.pem` | 开发者公钥，指纹 `2e7e 0e68 201e 965b` |
| `keys/compass-signing-key.pem` | 私钥。**不要外传、不要提交到 git**，以后每次打包都要用它 |

## 步骤

1. **车上已经装好 NBT Manager**，手机 NBT Manager 应用已和车配对。
2. **添加开发者密钥（只需一次）**：把 `developer-public.pem` 传到手机。
   手机应用：Car › Manage › Developer keys › Pick a key file，选中它，Send to the car。
   车机会问是否添加，核对指纹是 `2e7e 0e68 201e 965b`，选 Yes。
3. **安装**：把 `compass-0.5.1.nbt` 传到手机，在应用里导入并安装。
   车机的审核页会列出权限：后台运行（background）、MOST 总线、发送车辆指令（send car commands）。确认安装。
4. **打开演示模式**：在 Compass 的设置里把 **Demo: turn by itself** 设为 on。
   这样驻车时指南针也会自己转（36 秒一圈），不用开车就能看到动画。
5. **启动 Compass**。中控屏会显示一个状态页。
6. **把仪表切到显示导航指引的那个视图**（和原厂导航显示转向箭头的位置相同）。
   如果 iDrive 里"导航指引显示在 HUD/仪表"有开关，两种都试一下。
7. **不要开启原厂导航的路线引导**。原厂导航一画图，指南针会主动让出 12 秒。

## 状态页怎么读

| 行 | 含义 |
| --- | --- |
| `Cluster: drawing` | 正在往仪表发图。仪表上应该能看到 |
| `Cluster: measuring` | 正在询问仪表各绘图区的尺寸（开头几秒正常） |
| `Cluster: layout unknown` | 仪表没有回答任何尺寸。把设置 **Cluster layout** 改成 `classic` 再试，不行再试 `plane` |
| `Cluster: no cluster terminal` | MOST 注册表里没有 82/00。这台仪表不走这条路 |
| `Cluster: no MOST link` / `no MOST channel` | NBT Manager 没给 MOST 通道（版本太旧或权限没批） |
| `Cluster: navigation draws` | 原厂导航在画，指南针让路中 |
| `Cluster: cluster silent` | 仪表不回应，10 秒后重试 |
| `Terminal at 0101, layout classic, buffer 176x126` | 找到的终端地址、布局、图片缓冲区大小 |
| `Calls … refused` | 被仪表拒绝的指令数。不为 0 时日志里有细节 |
| `Fields: 17:309x330 18:305x44 …` | 仪表报告的各绘图区尺寸（十六进制句柄:宽x高） |
| `Cluster: no report from the service for 12 s` | 后台服务没有在运行或被卡住。看 service 日志 |

## 可能看到的结果

- **指南针和文字都出来了**：最好的情况。看看位置、大小、颜色，拍张照。
- **只有文字没有图，或只有图没有文字**：拍照，带日志。
- **表盘文字语言**：设置 **Labels** 默认 `auto`，跟随 NBT Manager 的语言；也可固定为 `zh` 或 `en`。
  中控状态页同样跟随 NBT Manager 的语言。
- **颜色不对或看不见**：改 **Needle colour index**（4/7/5/3）。同一个编号白天和夜间颜色可能不同。
- **什么都没有**：看状态页停在哪一行，带日志回来。

## 请带回来的东西

1. 仪表的照片（有没有显示都拍一张），以及中控状态页的照片。
2. **日志**：手机应用里 Compass 的日志（应用日志和 service 日志都要）。
   里面有 `handle xx: 宽x高` 这样的行，是仪表每个绘图区的真实尺寸，下一版就靠它来适配。
3. 如果方便，把 **Debug log** 设为 on 再跑一次，日志会记录终端上的每一条消息。

## 测完以后

- 想让它随车启动：NBT Manager 设置里对 Compass 打开 "Start with the car on"（只启动后台服务）。
- 想关掉：设置 **Compass in the cluster** 改为 off，或在 NBT Manager 里停止/卸载 Compass。
- 真实航向来自车辆导航的定位（MOST CD/01 0x203），**只有车动起来才会更新**；
  停车时显示上次行驶记下的方向。关闭 Demo 后开一小段路即可验证。

## 重新打包

```sh
# 需要 ../sdk（release/sdk.ref 指定的提交，含子模块）和 ../manager
make -C ../sdk toolchain            # 只需一次
make -j"$(nproc)" host test         # 电脑上的测试
make -j"$(nproc)" native
make APP_KEY=keys/compass-signing-key.pem APP_VERSION=0.5.2 APP_SEQ=5002 package
```

`APP_SEQ` 每次发布必须比上一次大，车机才会当作更新。
