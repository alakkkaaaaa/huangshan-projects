# 洪起桌宠：素材与分层动画

当前默认使用像素人物，预览中也可以切换真人照片或原来的圆形角色。

素材由内置 image_gen 编辑工具制作，保留照片中人物的短发、脸型、黑色上衣及姿态。均为透明 PNG，尺寸 1086×1448。原图和生成文件保留，项目使用其副本。

## 项目素材

| 帧 | 像素人物 | 真人照片 |
| --- | --- | --- |
| 闭嘴、睁眼基准 | [neutral.png](pixel-person/neutral.png) | [neutral.png](portrait/neutral.png) |
| 微张嘴 | [talk-small.png](pixel-person/talk-small.png) | [talk-small.png](portrait/talk-small.png) |
| 张嘴 | [talk-open.png](pixel-person/talk-open.png) | [talk-open.png](portrait/talk-open.png) |
| 微笑 | [happy.png](pixel-person/happy.png) | [happy.png](portrait/happy.png) |
| 疑惑 | [curious.png](pixel-person/curious.png) | [curious.png](portrait/curious.png) |
| 难过 | [sad.png](pixel-person/sad.png) | [sad.png](portrait/sad.png) |
| 闭眼 | [blink.png](pixel-person/blink.png) | [blink.png](portrait/blink.png) |
| 半闭眼 | [eyes-half.png](pixel-person/eyes-half.png) | [eyes-half.png](portrait/eyes-half.png) |

## 动画实现

- 身体和头部始终使用 neutral 基准图，不切换整个人物。
- 眼睛只在眼部蒙版范围切换，嘴巴只在口部蒙版范围切换；蒙版边缘轻微羽化，局部图层约 55 ms 渐变过渡。
- 眨眼按睁眼 → 半闭 → 闭眼 → 半闭 → 睁眼进行，眼睛和嘴巴使用独立定时器，眨眼可在说话时发生。
- 说话按闭嘴、微张、张嘴和短暂停顿轮换，当前为状态模拟，没有真实声音或音素同步。
- 眼睛和嘴巴的手动按钮只修改相应图层；点击状态按钮恢复自动动画。
- 已预留 `pet-audio-level` 事件接收 0—1 的真实音频幅度，正式接入仍需本地语音服务。
- 桌宠已命名为洪起。漫画情绪装饰由 SVG/CSS 绘制，独立于眼睛和嘴巴图层：生气为十字星与冒气、疑惑为问号、开心为星星与爱心、平静为小花与轻风。
- 运行时使用完整源帧的局部蒙版。生成独立小尺寸图块、转换 LVGL 资源及开发板性能验证属于后续工作；本次未烧录开发板。

## 提示词与来源

素材提示词的共同约束为：保持人物身份、画布尺寸、头部位置、身体和光照不变；仅修改指定眼睛或嘴部；透明背景，无文字。像素版另要求统一像素网格、有限色板和清晰方形像素。

逐帧提示词、生成方式与源文件路径记录在 [generation-manifest.json](generation-manifest.json) 和 [pixel-generation-manifest.json](pixel-generation-manifest.json)。其中第一个清单还包含两个基准素材的说明，第二个清单包含像素表情各帧的完整提示词。
