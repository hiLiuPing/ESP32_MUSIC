# EmbeddedGUI 原生 1-bit 单色屏支持改造方案

> 目标：在不改变现有 RGB565 / ARGB8888 彩色构建行为的前提下，通过编译期宏增加通用原生 1-bit 单色渲染路径。MONO1 与具体屏幕硬件解耦；当前优先验证 SPI 驱动的反射式单色 LCD，同时为 OLED、Memory LCD 和电子纸保留独立驱动适配能力。
>
> 版本依据：截至 2026-12-18 的 EmbeddedGUI GitHub `main`、1.1.0
> 在线文档，以及本地仓库 `74f9b5b` 的实际源码。前 14 节保留原有设计推演；
> 已落地的类型、接口、资源格式、ST7305 适配、构建结果和已知差距统一记录在第
> 15 节“实际落地记录”中。与第 15 节冲突时，以实际源码和第 15 节为准。

## 1. 设计结论

建议增加独立的 `EGUI_CONFIG_COLOR_DEPTH=1` 构建分支，沿用现有
PFB、脏矩形、Canvas、控件和动画框架，不要把 OLED 当成"RGB565
渲染后由驱动转单色"的普通显示设备。

关键原则：

1.  **1-bit 是渲染目标格式**：PFB 每像素只占 1 bit，Canvas
    写入时直接更新位图。
2.  **彩色代码路径保持原样**：所有新逻辑放在
    `#if EGUI_CONFIG_COLOR_DEPTH == 1` 分支；16/32-bit
    路径尽量不改语义。
3.  **颜色语义转为亮度/灰度阈值**：主题色、控件颜色仍可使用既有颜色
    API；1-bit 后端将其映射为 ON/OFF。
4.  **Alpha
    不能简单忽略**：半透明混合在单色屏上必须按覆盖率转换为像素开/关，建议支持阈值模式和可选有序抖动模式。
5.  **驱动接口明确 1-bit 数据布局**：PFB 的 `draw_area` 数据不再是
    `egui_color_int_t[w*h]`，而是紧凑位图；推荐采用行字节对齐的
    MSB-first 格式，并在驱动端转换为 SSD1306 页布局。
6.  **第一阶段限制高级效果**：先保证基本图元、文字、裁剪、脏区、图片和控件可用；渐变、阴影、复杂
    AA、彩色图像不应默认为高质量支持。


### 1.1 支持范围：通用单色显示，而非 OLED 专用

MONO1 后端应只定义 GUI 层的像素语义、内存布局和绘制行为。它不应假设屏幕是 OLED，也不应把刷新协议、驱动电压、扫描方式或光学极性写死在 Canvas 中。

目标设备至少分为以下类别：

| 显示类别 | 典型设备/形态 | GUI framebuffer | 驱动层需要处理的差异 |
|---|---|---|---|
| 单色 OLED | SSD1306、SH1106、SH1107 | MONO1 | Page 显存布局、列偏移、SPI/I2C 命令和数据传输 |
| 反射式单色 LCD | 全反射式点阵 LCD | MONO1 | 像素极性、COM/SEG 扫描、控制器显存映射、刷新时序 |
| 半反射式单色 LCD | 反射/透射混合点阵 LCD | MONO1 | 通常由 LCD 控制器处理扫描和偏压，驱动负责显存写入与模式配置 |
| Memory LCD | Sharp LS 系列等 | MONO1 | 行地址、VCOM 翻转、局部更新协议 |
| 黑白电子纸 | 黑白两色 E-paper | MONO1（基础模式） | 刷新窗口、全刷/局刷、波形 LUT、BUSY 等待、残影控制 |
| 其他点阵单色屏 | SPI、I2C、8080、并口或 GPIO 屏 | MONO1 | 按控制器定义转换数据布局和发送协议 |

注意：传统段码 LCD（仅有固定段电极、没有任意点阵像素寻址）并不天然适合通用 GUI。它需要单独的段码映射/控件适配层，不能仅凭 MONO1 framebuffer 就宣称完整支持。

### 1.2 必须拆分的四层职责

```text
Widget / View / Layout
        |
        v
Canvas：绘制、裁剪、文字、图元、Alpha/Mask
        |
        v
MONO1 PFB：1-bit 像素缓存、stride、bit order
        |
        v
Display Backend：脏区、像素格式转换、刷新策略
        |
        +---- OLED Driver
        +---- Reflective LCD Driver
        +---- Memory LCD Driver
        +---- E-paper Driver
        +---- Custom Mono Driver
```

- **Canvas 层**：只负责把 GUI 内容绘制为逻辑上的亮/暗像素。
- **PFB 层**：只负责存储 MONO1 像素，不知道屏幕是发光还是反射。
- **Display Backend 层**：负责将 PFB 区域转换成设备所需的位序、扫描方向、极性和传输格式。
- **Panel Driver 层**：负责控制器初始化、电气配置、总线传输、刷新时序和设备专属行为。

不能在 Canvas 中加入 `if (SSD1306)`、`if (EPAPER)` 或反射式 LCD 的特殊判断。

### 1.3 逻辑像素与物理像素必须分离

建议将 MONO1 的逻辑像素统一定义为：

- `0`：逻辑背景/暗像素（GUI 语义中的 OFF）。
- `1`：逻辑前景/亮像素（GUI 语义中的 ON）。

实际设备的物理 bit 含义由驱动配置决定。部分控制器写 1 点亮，另一些设备可能需要写 0 点亮；反射式 LCD 还可能使用“像素 ON”表示深色墨态，而不是发光。

因此建议在 display descriptor 中定义：

```c
typedef struct {
    uint8_t bit_order;       // MSB_FIRST / LSB_FIRST
    uint8_t bit_polarity;    // NORMAL / INVERTED
    uint8_t scan_direction;  // NORMAL / X_MIRROR / Y_MIRROR / XY_MIRROR
    uint8_t pixel_layout;    // ROW_MAJOR / PAGE / DEVICE_NATIVE
    uint16_t width;
    uint16_t height;
} egui_mono1_display_format_t;
```

以上是设计示意，实际字段类型和枚举应与项目现有 display/core API 对齐。驱动也可以不使用统一 descriptor，而在自己的 `draw_area` 中完成转换；但这些属性必须明确，不能隐式依赖 OLED 假设。

### 1.4 刷新模型必须可扩展

不要把“调用 draw_area 后立即完成刷新”作为所有单色屏的唯一模型：

- OLED / 普通 LCD：通常可按脏矩形或行/页写入，刷新延迟较低。
- Memory LCD：可能需要每行地址、VCOM 状态维护和特定写入序列。
- E-paper：提交图像后可能经历 BUSY 等待；全刷和局刷成本不同，可能需要合并脏区、刷新节流及残影管理。

因此 GUI 核心应继续使用通用 flush/完成通知机制；电子纸驱动内部实现自己的刷新队列和状态机。不要让 Canvas 等待电子纸刷新完成，也不要在驱动忙时提前复用仍被 DMA/控制器读取的 PFB。

建议为未来扩展预留 display 能力描述，例如 `partial_update`、`async_flush`、`requires_full_refresh`、`supports_invert` 等，但第一阶段不必一次性把所有能力抽象成复杂框架。优先复用现有 `draw_area`、flush 和完成通知接口。

## 2. 当前架构与改造边界

公开文档确认的渲染链路：

``` text
egui_view_invalidate()
  -> egui_core_update_region_dirty()
  -> egui_check_need_refresh()
  -> egui_core_draw_view_group_pre_work()
  -> egui_polling_refresh_display()
  -> egui_core_draw_view_group()
  -> egui_canvas_* 绘制函数
  -> PFB draw_area(core, x, y, w, h, data)
  -> display flush()
```

核心对象与接口：

-   `egui_canvas_t` 保存
    `egui_color_int_t *pfb`、`pfb_region`、工作区域、alpha、mask。
-   `egui_canvas_draw_point()` 是大量图元最终落像素的关键路径。
-   Display Driver 的 `draw_area(core, x, y, w, h, data)` 接收 PFB
    区域数据。
-   配置入口是 `src/config/egui_config.h`，应用级覆盖在
    `app_egui_config.h`，默认配置分散在
    `egui_config_default.h`、`egui_config_multi_default.h` 等文件。

**改造范围不是只改 OLED 驱动。** 若仅在 `draw_area()` 把 RGB565
转黑白，RAM 仍按每像素 2 字节占用，Canvas 仍执行彩色混合，且会丢失原生
1-bit PFB 的价值。

## 3. 宏配置方案

### 3.1 色深宏扩展

现有文档描述 `EGUI_CONFIG_COLOR_DEPTH` 支持 16/32（渲染文档另有 8/16/32
描述）。建议正式扩展为：

``` c
#define EGUI_CONFIG_COLOR_DEPTH 1   // 1=MONO1, 16=RGB565, 32=ARGB8888
```

在 `src/config/egui_config_validate.h` 中增加合法值检查：

``` c
#if (EGUI_CONFIG_COLOR_DEPTH != 1) && \
    (EGUI_CONFIG_COLOR_DEPTH != 8) && \
    (EGUI_CONFIG_COLOR_DEPTH != 16) && \
    (EGUI_CONFIG_COLOR_DEPTH != 32)
#error "Unsupported EGUI_CONFIG_COLOR_DEPTH"
#endif
```

若当前分支实际不支持 8-bit
framebuffer，应按源码现状保留原合法值集合，不要因为文档有 8-bit
就顺手扩大支持范围。

### 3.2 建议增加的单色配置宏

放在配置默认头中，使用 `#ifndef`：

``` c
#ifndef EGUI_CONFIG_MONO1_BIT_ORDER
#define EGUI_CONFIG_MONO1_BIT_ORDER 0  // 0=MSB first, 1=LSB first
#endif

#ifndef EGUI_CONFIG_MONO1_BACKGROUND
#define EGUI_CONFIG_MONO1_BACKGROUND 0 // 0=黑底，1=亮底
#endif

#ifndef EGUI_CONFIG_MONO1_THRESHOLD
#define EGUI_CONFIG_MONO1_THRESHOLD 128
#endif

#ifndef EGUI_CONFIG_MONO1_ALPHA_MODE
#define EGUI_CONFIG_MONO1_ALPHA_MODE 0 // 0=阈值，1=有序抖动
#endif

#ifndef EGUI_CONFIG_MONO1_DITHER
#define EGUI_CONFIG_MONO1_DITHER 0
#endif

#ifndef EGUI_CONFIG_MONO1_ENABLE_COLOR_CONVERT
#define EGUI_CONFIG_MONO1_ENABLE_COLOR_CONVERT 1
#endif
```

建议第一版只开放
`COLOR_DEPTH=1`、阈值、前景/背景极性、位序。抖动后续再开，避免一次改造引入过多变量。

### 3.3 PFB 内存计算

RGB565：

``` c
bytes = width * height * 2;
```

MONO1：

``` c
bytes = ((width + 7) / 8) * height;
```

建议统一定义：

``` c
#if EGUI_CONFIG_COLOR_DEPTH == 1
#define EGUI_COLOR_BYTES_PER_PIXEL 0  // 禁止用此值做除法
#define EGUI_PFB_STRIDE_BYTES(w) (((w) + 7) / 8)
#define EGUI_PFB_BUFFER_SIZE(w, h) (EGUI_PFB_STRIDE_BYTES(w) * (h))
#elif EGUI_CONFIG_COLOR_DEPTH == 16
...
#endif
```

不要继续使用 `width * height * (COLOR_DEPTH / 8)` 这种表达式，因为 1/8
会被整数除法截断为 0。所有 PFB
分配、双缓冲、清零、拷贝、内存统计必须统一调用尺寸宏。

注意：PFB 宽度不要求是 8 的倍数。每行末尾未使用 bit
必须清零或在绘制/传输时屏蔽，不能把下一行的首像素接到上一行尾部。

## 4. 必须修改的模块和函数

以下按优先级列出。文件名为仓库公开架构中的模块定位；实施时用 `rg`
搜索函数名和 `pfb` 字段确认实际源文件。

### P0：颜色与像素类型

**定位：** `src/common`、`src/color` 或定义 `egui_color_t` /
`egui_color_int_t` 的头文件。

需要核对/修改：

-   `egui_color_t`：保留现有逻辑颜色类型，避免把主题色 API 改成 bool。
-   `egui_color_int_t`：不能让 1-bit
    构建仍被当作普通整数像素数组。建议在 1-bit 下将 PFB 类型单独定义为
    `uint8_t`，并通过 `egui_pfb_pixel_t` 作为 PFB 存储类型。
-   颜色构造宏：`EGUI_COLOR_RED`、`EGUI_COLOR_WHITE` 等继续可编译；在
    1-bit 模式下由转换函数映射，不要求所有控件改写颜色常量。
-   增加 `egui_color_to_mono1(color)`：计算亮度并按阈值输出 0/1。
-   增加 `egui_color_luma(color)`：按实际颜色格式提取 RGB
    并计算亮度。建议整数公式： `Y = (77*R + 150*G + 29*B) >> 8`。
-   定义逻辑 ON/OFF 与物理 bit 的映射，统一处理黑底白字、白底黑字。

**重要：** 不要把 `egui_color_t` 本身改成
1-bit，否则主题、资源、控件接口以及彩色构建都会受到连锁影响。

### P1：Canvas 像素写入（最关键）

**文件定位：** `src/canvas/egui_canvas.h`、对应 `.c`。

#### `egui_canvas_t`

当前 `pfb` 是 `egui_color_int_t *`。建议改成条件类型：

``` c
#if EGUI_CONFIG_COLOR_DEPTH == 1
typedef uint8_t egui_pfb_pixel_t;
#else
typedef egui_color_int_t egui_pfb_pixel_t;
#endif

struct egui_canvas {
    ...
    egui_pfb_pixel_t *pfb;
    ...
};
```

也可保留原字段名但调整其类型。不要在单色分支将其强转为
`egui_color_t *`。

#### `egui_canvas_draw_point(x, y, color, alpha)`

必须增加 MONO1 分支：

1.  计算 PFB 内坐标 `px/py`。
2.  计算 `byte_index = py * stride + (px >> 3)`。
3.  计算 bit mask（MSB-first：`0x80 >> (px & 7)`）。
4.  将逻辑颜色转为目标 ON/OFF。
5.  根据 alpha 决定是否写入：
    -   alpha=0：不改变；
    -   alpha=100：直接写 ON/OFF；
    -   中间 alpha：第一版使用固定阈值/覆盖率判定；推荐后续增加 4×4
        Bayer 有序抖动，避免半透明控件整体消失或整体变实。
6.  应用 mask 时，先求有效覆盖率，再决定 bit，不可把 mask alpha
    当颜色值。

建议抽出内部函数：

``` c
static inline void egui_canvas_mono1_set_pixel(
    egui_canvas_t *self, int16_t x, int16_t y,
    uint8_t on, uint8_t coverage);
```

位写入必须使用 read-modify-write，保护同一字节中其他 7 个像素。

#### 清屏/填充函数

搜索并检查：

-   `egui_canvas_clear`
-   `egui_canvas_fill`
-   `egui_canvas_draw_rect`
-   `egui_canvas_draw_rect_fill`
-   所有直接写 `pfb[i]` 的代码

单色填充不能用 `memset(pfb, color, pixel_count)`。对整字节区域可用
`memset(0x00/0xFF)`，首尾非对齐区域必须按 bit 写入。

### P2：Canvas 混色、Alpha、Mask

重点检查所有执行像素颜色混合的底层函数：

-   `egui_color_mix()` / `egui_color_mix_with_alpha()`（以实际命名为准）
-   `egui_canvas_set_alpha()`、`egui_canvas_get_alpha()`、`egui_canvas_mix_alpha()`
-   `egui_canvas_set_mask()`、`egui_canvas_clear_mask()`
-   `egui_canvas_calc_work_region()`
-   图片 alpha mask、圆角 mask、渐变 mask 的采样和合成路径

单色模式不能对 1-bit 数据调用 RGB565
混色函数。应把混色过程转换成覆盖率：

`coverage_out = (foreground_coverage * alpha + background_coverage * (100-alpha)) / 100`

最终再量化为 0/1。若当前 Canvas 的 mask 返回 0..255 alpha，应直接沿用该
alpha 精度，不要先降成 0..100。

**建议策略：**

-   默认：alpha 阈值量化，速度快、ROM/RAM 小。
-   可选：4×4 Bayer 抖动，适合半透明阴影、抗锯齿边缘。
-   不建议第一版实现全误差扩散抖动：它跨像素/跨行有状态，不适合 PFB
    分块和脏区局部重绘，容易产生块边界不一致。

### P3：PFB 分配、清零、交换和刷新

**定位：** `src/core`、`src/display`、`src/canvas` 中管理 PFB 的代码。

逐项搜索：

-   PFB buffer malloc/static array 定义
-   PFB buffer size 计算
-   `memset` 清屏
-   PFB 双缓冲索引切换
-   PFB 内容复制/交换
-   PFB region stride 计算
-   `egui_polling_refresh_display()`
-   `egui_pfb_notify_flush_complete()`

改造要求：

1.  PFB 每行 stride 使用 `(pfb_width+7)/8`。
2.  双缓冲每块大小使用 `EGUI_PFB_BUFFER_SIZE()`。
3.  清背景时按背景极性填充 0x00 或 0xFF。
4.  PFB 局部块的 x 坐标可能不是 8 对齐；Canvas 内部按本 PFB
    的局部坐标寻址，不能按屏幕绝对 x 直接移位。
5.  PFB buffer 交给驱动时必须携带或可推导 stride、bit order、极性。现有
    `draw_area` 签名没有 stride
    参数，第一版可约定紧凑行对齐；更稳妥的做法是增加 `draw_area_ex` 或
    display format 描述，不要破坏旧 ABI。
6.  DMA 异步刷新时，驱动必须在传输完成后通知
    `egui_pfb_notify_flush_complete()`；不能在 DMA 仍读取 buffer 时让
    GUI 重用该 buffer。

### P4：Display Driver 接口

现有公开接口：

``` c
void (*draw_area)(egui_core_t *core,
                  int16_t x, int16_t y, int16_t w, int16_t h,
                  const egui_color_int_t *data);
```

建议不直接改变旧函数指针类型，避免彩色端口全部修改。推荐兼容方案：

``` c
#if EGUI_CONFIG_COLOR_DEPTH == 1
typedef uint8_t egui_display_pixel_t;
#else
typedef egui_color_int_t egui_display_pixel_t;
#endif

void (*draw_area)(..., const egui_display_pixel_t *data);
```

若该类型会影响外部端口 ABI，则增加新接口：

``` c
void (*draw_area_mono1)(..., const uint8_t *data, uint16_t stride_bytes);
```

并在注册/初始化时按编译期格式选择。禁止同一个 `draw_area`
在不同构建中偷偷改变数据解释而没有明确文档。

**OLED 驱动适配：**

-   EmbeddedGUI PFB：建议行主序、每行字节对齐、MSB-first。
-   SSD1306 GDDRAM：通常按 page 组织，一个字节对应垂直方向 8
    个像素，布局与行主序不同。
-   因此在 `draw_area` 中增加小块转置/打包，将 PFB 的行主序 bit 转成
    SSD1306 page buffer，再通过 SPI/I2C 写入。
-   SH1106 需额外处理列偏移；不要把控制器差异放入 Canvas。

### P5：图元与抗锯齿

图元通常最终调用 `egui_canvas_draw_point()`，因此若像素写入、alpha、mask
语义正确，大量图元无需单独重写。但仍要检查是否存在绕过 Canvas 的直接 PFB
写入。

重点验证：

-   点、水平/垂直线、普通线、线段、折线
-   矩形、圆角矩形、三角形
-   圆、弧、贝塞尔曲线
-   填充多边形、椭圆
-   HQ 4×4 子像素 AA 路径
-   线帽、圆帽、边缘覆盖率

**AA 方案：** 不要在单色模式下简单关闭所有 AA。让 AA 输出 coverage，再由
MONO1 像素写入器量化。阈值模式可作为默认；抖动模式作为可选。圆/线 HQ
算法若直接对 RGB 颜色做多次混合，需改为 coverage
累积或走统一单色混合函数。

### P6：文字与字体

文字绘制一般通过 Canvas 像素/遮罩输出，需确认：

-   字体 glyph bitmap 的 1/2/4/8-bit alpha 解码
-   UTF-8 解码和字形定位不应改变
-   字体抗锯齿 alpha 映射到 MONO1 coverage
-   粗体、描边、阴影等文字效果是否依赖颜色混合
-   文字背景透明时不得把未绘制像素清零

推荐先支持 1-bit glyph（无灰度）和 8-bit alpha glyph；2/4-bit
可按已有解码能力复用。低 RAM OLED 项目可优先使用 1-bit 字体资源，减少
ROM。

### P7：图片与资源格式

现有图片资源包括 RGB32、RGB565、调色板 1/2/4/8-bit、Alpha mask
1/2/4/8-bit 等。注意"1-bit 图片资源"与"1-bit framebuffer"不是一回事。

建议：

-   1-bit framebuffer 可显示既有 RGB565/RGB32
    图片：读取源像素、转亮度、阈值量化。
-   调色板图片：先查 palette 颜色，再转亮度。
-   Alpha mask：作为 coverage，不要当作黑白颜色。
-   1-bit 黑白图片：可增加零拷贝/快速 blit 路径，但必须匹配 bit
    order、stride、前景背景极性。
-   图片缩放：插值结果先计算亮度/coverage，再量化；避免在 bit buffer
    上做 RGB 插值。
-   SVG、渐变、QOI/RLE
    等功能可先标记为可选或受限，确保关闭时不影响基础构建。

### P8：Display 多屏和异构屏

当前框架支持多 display/core。需要明确色深是**编译期全局**还是**每
display 独立**：

-   最小改造：整个固件一个 `EGUI_CONFIG_COLOR_DEPTH`，所有 display
    同格式。
-   进阶改造：每个 display 有独立 framebuffer format，Canvas/PFB
    类型需能按 core 运行时分派，复杂度明显增加。

第一版强烈建议选择全局编译期色深。不要声称同一固件可同时让主屏
RGB565、副屏 MONO1，除非完成每 core 独立 PFB 类型与绘制分派。

## 5. 哪些模块原则上不需要改

如果底层 Canvas 统一接管颜色到 1-bit 的转换，以下上层模块原则上保持 API
不变：

-   View / Layout / Container / Page / Activity
-   Button、Label、Switch、Checkbox、Slider 等控件
-   输入事件、触摸/按键路由
-   动画时间轴和插值器（但 Color 动画需在最终绘制时量化）
-   脏矩形区域计算（但要测试 1-bit PFB 字节边界）
-   UTF-8 解码、文本排版、控件布局

需要特别留意：Color 动画仍可插值逻辑颜色，最后由 Canvas 映射为
ON/OFF；但这会呈现为阈值跳变。若想要平滑灰阶动画，必须启用抖动或改变动画视觉设计。

## 6. 推荐的通用 MONO1 数据格式与设备驱动适配

### 6.1 PFB 内部格式

推荐定义：

-   行主序（row-major）
-   每行独立字节对齐
-   MSB-first：x=0 对应 `0x80`
-   `stride_bytes = (w + 7) / 8`
-   逻辑 1 表示亮像素，逻辑 0 表示灭像素；物理反相由 display 驱动处理

示例：8 像素 `黑 白 白 黑 白 黑 黑 白`，若白为 ON，MSB-first 字节为
`0b01101001`（假设从左到右映射 bit7 到 bit0）。

### 6.2 OLED page 格式示例（仅属于 OLED 驱动，不是 MONO1 通用格式）

SSD1306 常见 GDDRAM 按 page 存储：一个 byte 表示同一列连续 8 行像素。PFB
行主序不能直接 memcpy 到 GDDRAM。

驱动转换伪代码：

``` c
for (int page = y0 / 8; page <= y1 / 8; ++page) {
    for (int x = x0; x <= x1; ++x) {
        uint8_t out = 0;
        for (int bit = 0; bit < 8; ++bit) {
            int y = page * 8 + bit;
            if (y >= y0 && y <= y1 && mono1_get_pixel(data, stride, x-x0, y-y0)) {
                out |= (uint8_t)(1u << bit);
            }
        }
        oled_buffer[...] = out;
    }
}
```

若 PFB 的 y 起点/高度非 8 对齐，必须保留 OLED 对应 page
中未覆盖的其他像素，或采用全屏影子缓冲；否则局部脏区刷新会擦掉相邻区域内容。推荐
OLED 驱动维护少量 page 暂存或完整 1-bit framebuffer（128×64 仅 1024
bytes），根据脏区更新对应字节。

### 6.3 反射式单色 LCD 适配要求

反射式/全反射式 LCD 与 OLED 共用 MONO1 Canvas 和 PFB，不共用 OLED 的 page 写入假设。驱动应根据 LCD 控制器的数据手册实现：

- 显存 RAM 的行列寻址与像素打包格式；
- SEG/COM 扫描方向、行列映射和必要的镜像；
- 逻辑黑/白到控制器 bit 的映射；
- 控制器初始化、偏压/驱动模式和刷新时序；
- 若控制器支持局部写入，则将 GUI 脏矩形转换为控制器可接受的更新范围。

若控制器只支持整行或整页写入，驱动应扩大刷新区域并维护未修改像素，不能把局部刷新以外的像素清空。

### 6.4 Memory LCD 适配要求

Memory LCD 的图像 RAM 与刷新协议可能包含行地址、写入极性、VCOM 反转等要求。VCOM 维护属于驱动/设备服务层，不应放入 GUI Canvas。GUI 只提交变化的 MONO1 区域；驱动负责将脏区拆成设备要求的行数据并执行 VCOM 规则。

### 6.5 黑白电子纸适配要求

黑白电子纸可先采用 MONO1 作为黑/白图像源，但驱动需要额外处理：

- 全屏刷新与局部刷新模式；
- 刷新窗口对齐（例如按字节、按行或控制器窗口约束）；
- 黑白极性和设备原生位序；
- BUSY 状态、异步完成通知和刷新超时；
- 全刷周期、局刷次数限制、残影清理；
- 控制器波形/LUT 与温度补偿（由具体面板和控制器决定）。

电子纸的局部刷新能力、灰阶能力和波形要求高度依赖面板及控制器。不能承诺所有电子纸都支持任意频率的任意脏矩形刷新。若需要 4 灰阶或更多灰阶，应另行设计多平面/多 bit-depth framebuffer 或灰阶量化输出，不能把它混同于纯 MONO1。

## 7. 实施顺序（建议分阶段提交）

### 阶段 A：格式和内存基础

1.  增加 `EGUI_CONFIG_COLOR_DEPTH=1` 合法值。
2.  增加 PFB stride/size 宏。
3.  增加 `egui_pfb_pixel_t`。
4.  修改 PFB 分配、清零、双缓冲、复制。
5.  做编译期静态检查和最小 PFB 测试。

验收：128×64 全屏 MONO1 framebuffer 为 1024 bytes；PFB 32×8 为 32
bytes（单缓冲）。

### 阶段 B：Canvas 单色写入

1.  修改 `egui_canvas_t.pfb` 类型。
2.  实现 mono bit get/set。
3.  改造 `egui_canvas_draw_point()`。
4.  改造 clear/fill/rect 基础路径。
5.  加入颜色亮度和极性映射。

验收：点、线、矩形、填充矩形、裁剪、PFB 边界均正确。

### 阶段 C：透明度和图元

1.  把 alpha/mask 输出统一转换为 coverage。
2.  让基本 AA 路径输出 coverage。
3.  接通圆、弧、线段、圆角矩形等。
4.  增加可选 4×4 Bayer 抖动。

验收：半透明边缘不会出现整块消失；PFB 分块边界无明显断层。

### 阶段 D：字体、图片、控件

1.  验证 glyph alpha 解码。
2.  RGB 图片转单色。
3.  验证控件主题颜色映射。
4.  检查动画颜色变化。
5.  对暂不支持的效果给出编译期提示或文档限制。

验收：HelloSimple、HelloBasic 的代表控件能在单色模拟器上正常显示。

### 阶段 E：OLED 驱动和回归

1.  新增 SSD1306/SH1106 示例 port。
2.  实现行主序 PFB 到 page 格式转换。
3.  测试非 8 对齐脏矩形。
4.  测试 DMA/同步 flush。
5.  对 RGB565/ARGB8888 构建做完整回归。

## 8. 必须增加的测试用例

### 位操作单元测试

-   x=0、1、7、8、9、15、16
-   宽度 1、7、8、9、15、16、17
-   高度 1、7、8、9、15
-   PFB stride 与屏幕宽度不同
-   首尾 bit 非对齐的矩形写入
-   两个相邻 PFB 块在 bit 边界处拼接

### Canvas 测试

-   黑/白/红/绿/蓝颜色阈值映射
-   黑底白字、白底黑字
-   alpha=0/25/50/75/100
-   mask 与 alpha 叠加
-   文字 glyph alpha
-   圆/线 HQ AA
-   图片缩放和透明图片
-   清屏和局部刷新

### 回归测试

-   `COLOR_DEPTH=16` 与现有输出逐像素一致
-   `COLOR_DEPTH=32` 与现有输出逐像素一致
-   关闭 MONO1 宏时不增加额外 RAM
-   MONO1 构建不链接无用 RGB 混色代码（允许逻辑颜色常量仍存在）
-   PFB 双缓冲、DMA 完成通知无竞争

## 9. 风险点与规避方案

  -------------------------------------------------------------------------------
  风险                    原因                         规避
  ----------------------- ---------------------------- --------------------------
  PFB 分配为 0            `1/8` 整数除法               使用 stride/size 宏

  相邻像素被破坏          bit 写入未做                 统一 bit set helper
                          read-modify-write            

  OLED 局部刷新丢像素     SSD1306 page                 驱动转换并保留 page 其他
                          布局与行主序不同             bit

  PFB 分块出现接缝        抖动坐标使用块内坐标         Bayer 坐标使用屏幕绝对坐标

  半透明控件消失          alpha 直接阈值化             coverage + 可选抖动

  彩色功能回归            修改公共颜色类型或通用路径   只在 `COLOR_DEPTH==1`
                                                       条件分支改动

  多屏格式混乱            全局编译期像素类型           第一版限定全局同色深

  图片显示异常            把 1-bit framebuffer 等同    图片源格式独立解码再量化
                          1-bit 图片                   
  -------------------------------------------------------------------------------

## 10. 建议的源码检索清单

在本地仓库根目录执行：

``` bash
rg -n "egui_canvas_draw_point|egui_canvas_t|pfb" src
rg -n "egui_color_int_t|egui_color_t|COLOR_DEPTH" src
rg -n "draw_area|egui_polling_refresh_display|egui_pfb_notify_flush_complete" src porting driver
rg -n "memset|memcpy|sizeof\\(egui_color_int_t\\)" src
rg -n "mix_alpha|set_mask|clear_mask|mask" src/canvas src
rg -n "draw_image|image.*alpha|palette|glyph|font" src
```

重点不是只搜索函数声明，还要查所有
`pfb[index]`、`pfb + offset`、`width * height`、`sizeof(egui_color_int_t)`
的直接使用。它们是 1-bit 迁移最容易漏掉的地方。

## 11. 推荐配置示例

``` c
// app_egui_config.h
#define EGUI_CONFIG_SCREEN_WIDTH       128
#define EGUI_CONFIG_SCREEN_HEIGHT      64

#define EGUI_CONFIG_COLOR_DEPTH        1

#define EGUI_CONFIG_PFB_WIDTH          128
#define EGUI_CONFIG_PFB_HEIGHT         8

#define EGUI_CONFIG_PFB_BUFFER_COUNT   1

#define EGUI_CONFIG_MONO1_BIT_ORDER    0
#define EGUI_CONFIG_MONO1_BACKGROUND   0
#define EGUI_CONFIG_MONO1_THRESHOLD    128
#define EGUI_CONFIG_MONO1_ALPHA_MODE   0
```

128×8 PFB 的单缓冲大小为 128 bytes；双缓冲为 256 bytes。128×64
全屏单色缓存为 1024 bytes。

## 12. 最终建议

**最合理的实现不是给 OLED 驱动增加一个 RGB565 转黑白函数，而是给
EmbeddedGUI 增加真正的 MONO1 framebuffer backend。**

建议的核心改造顺序：

1.  `egui_config_validate.h`：允许 `COLOR_DEPTH=1`。
2.  PFB 类型与内存计算：引入 `egui_pfb_pixel_t`、stride、size。
3.  `egui_canvas_draw_point()`：实现 1-bit 写入，是整个改造的核心。
4.  Alpha/Mask/AA：统一走 coverage 量化。
5.  PFB flush / display driver：定义明确的数据布局。
6.  图片/字体：复用源资源解码，输出时转换为单色。
7.  OLED port：负责控制器 page 布局和总线传输。
8.  运行 RGB565/ARGB8888 完整回归，确保旧彩色路径不变。

公开文档确认了 PFB、Canvas、`draw_area`
和配置入口的架构；但要形成可直接提交的 patch，还需要基于你本地仓库当前
commit 对所有直接访问 PFB
的代码做一次完整检索。不要仅凭本文的函数清单直接批量替换类型。


## 13. 通用单色屏的验收矩阵

不能只用 SSD1306 验证 MONO1，否则很容易把 OLED 的 page 显存格式、刷新行为误当成通用设计。建议至少覆盖：

| 测试对象 | 必须验证的能力 |
|---|---|
| OLED | MONO1 位图转换、非 8 对齐脏区、整屏刷新 |
| 反射式单色 LCD | 像素极性、行列映射、局部更新、屏幕镜像 |
| Memory LCD（如纳入支持） | 行更新协议、VCOM 维护、异步/周期性服务 |
| 黑白电子纸（如纳入支持） | 全刷/局刷、BUSY 状态、刷新完成通知、脏区合并 |

**最终架构要求：MONO1 是显示无关的 GUI 像素格式；OLED、反射式 LCD、Memory LCD、电子纸是不同的 display driver/backend。** 只有做到这一点，才算是 EmbeddedGUI 原生支持通用单色屏，而不是增加一个 OLED 专用输出模式。


---

# 14. 可直接执行的逐步开发计划（实施主线）

本节是实际开发时的执行顺序，优先级高于前面按模块罗列的说明。建议严格按步骤推进：**每一步先检查源码，再修改，再编译/测试，通过后再进入下一步**。不要一次性让 AI 全仓库批量替换 `egui_color_int_t` 或 `pfb` 类型。

## 14.1 项目目标与第一版边界

### 第一版必须完成（MVP）

1. `EGUI_CONFIG_COLOR_DEPTH=1` 可以独立编译。
2. MONO1 PFB 真正按 1 bit/pixel 存储，不是 RGB565 转黑白。
3. Canvas 的基础绘制、裁剪、清屏和填充正确。
4. 现有颜色 API 在单色构建中仍可使用，并能稳定映射成黑/白。
5. 基本文字和常用图元可正常显示。
6. PFB 的 stride、位序、逻辑像素极性有明确约定。
7. 有一个通用 MONO1 显示数据出口，以及 SPI 反射式 LCD 的独立适配层。
8. RGB565 / ARGB8888 原有构建通过回归测试。

### 第一版暂不作为阻塞项

- 多灰阶 framebuffer。
- 误差扩散抖动。
- 完整 SVG、复杂渐变和高级阴影。
- 同一固件内不同 display 使用不同 framebuffer 色深。
- 电子纸完整波形、温度补偿和残影管理。
- 未确认控制器型号前，具体反射式 LCD 的寄存器初始化和特殊刷新协议。

注意：第一版的 MONO1 必须是通用像素格式；SPI 反射式 LCD 是优先验证的硬件后端，不得将该屏控制器的显存布局写进 Canvas/PFB。

## 14.2 开发步骤总览

| 步骤 | 名称 | 主要目标 | 完成标志 |
|---|---|---|---|
| 0 | 源码盘点与基线 | 找准真实调用链，建立彩色基线 | 源码清单、基线构建和截图/测试结果 |
| 1 | 配置与类型系统 | 引入 MONO1 编译分支和 PFB 类型 | COLOR_DEPTH=1 能通过基础编译 |
| 2 | PFB 内存与位操作 | 正确计算 stride/size，完成 bit get/set | 位操作单元测试全通过 |
| 3 | Canvas 基础绘制 | 点、线、矩形、填充、裁剪 | 基础图元测试图正确 |
| 4 | 颜色、Alpha、Mask | 统一颜色量化和覆盖率处理 | 透明文字/边缘无明显错误 |
| 5 | 高级图元与 AA | 接通圆、弧、曲线和抗锯齿 | 常用图元测试通过 |
| 6 | 字体与文本 | 字形 alpha 输出到 MONO1 | 中英文文本正常显示 |
| 7 | 图片与资源 | 图片/调色板/透明通道转 MONO1 | 常用图片格式显示正确 |
| 8 | Display 数据接口 | 定义 stride、位序、极性、区域数据契约 | Mock Display 能验证数据正确 |
| 9 | SPI 反射式 LCD 后端 | 将通用 MONO1 数据转换成控制器格式 | 目标屏整屏和局部刷新正确 |
| 10 | 系统集成与回归 | 验证控件、刷新、内存和旧彩色模式 | MVP 验收清单全部通过 |

---

## 步骤 0：源码盘点与彩色基线（先做，不允许跳过）

**目标：** 先确认当前仓库的真实实现，避免根据文档猜函数名、猜数据结构或漏掉 PFB 的直接访问点。

### 具体任务

1. 固定仓库 commit、分支和编译工具链版本，记录 `git status`。
2. 找到并阅读以下定义和调用链：
   - `EGUI_CONFIG_COLOR_DEPTH` 的定义、默认值和合法值检查；
   - `egui_color_t`、`egui_color_int_t` 的定义及颜色构造宏；
   - `egui_canvas_t` 和 `egui_canvas_draw_point()`；
   - PFB 分配、清零、交换、复制和释放代码；
   - Display Driver 的 `draw_area`、flush 和完成通知；
   - alpha、mask、图片、字体和抗锯齿的底层绘制路径。
3. 全仓库检索所有直接访问 PFB 的代码，特别是：
   - `pfb[index]`、`pfb + offset`；
   - `width * height`；
   - `sizeof(egui_color_int_t)`；
   - 对 PFB 直接执行的 `memset` / `memcpy`；
   - 将 PFB 强转成颜色数组的代码。
4. 分别编译当前 RGB565 和 ARGB8888 配置，保存完整日志。
5. 运行现有 Demo，保存关键界面截图或可重复的基准测试输出。

### 交付物

- `mono1_source_inventory.md`：记录实际文件路径、结构体、函数、调用关系和所有 PFB 直接访问点。
- `baseline_build.md`：记录彩色构建命令、工具链、宏配置和结果。
- 一份明确的“必须修改 / 可以复用 / 暂缓支持”清单。

### 验收标准

- 能指出 PFB 从分配到最终 `draw_area` 的完整数据流。
- 能确认当前实际支持的色深，不根据文档描述推断。
- RGB565 / ARGB8888 基线构建均成功。
- 未完成源码盘点前，不开始批量修改公共类型。

## 步骤 1：配置宏和像素类型

**目标：** 让工程具备 MONO1 编译分支，但暂时不要求所有绘图功能已完成。

### 具体任务

1. 在配置验证处增加 `COLOR_DEPTH=1`，保留原有合法色深集合。
2. 在默认配置中增加 MONO1 配置项，至少包括：
   - 逻辑位序（内部推荐 MSB-first）；
   - 颜色亮度阈值；
   - 逻辑前景/背景定义；
   - Alpha 量化策略（第一版阈值模式）。
3. 定义 `egui_pfb_pixel_t`：MONO1 为 `uint8_t`，彩色模式保持原类型。
4. 明确区分以下概念，不要混为一个 typedef：
   - 逻辑颜色类型；
   - PFB 存储像素类型；
   - Display 输出数据类型。
5. 检查公开头文件、端口层和应用层是否依赖 `egui_color_int_t *pfb` 的具体类型。

### 交付物

- 配置宏和类型定义的独立提交。
- 一份 `MONO1` 数据约定说明：逻辑 0/1 的含义、内部位序、每行对齐规则。

### 验收标准

- `COLOR_DEPTH=1` 能通过配置预处理和基础编译。
- RGB565 / ARGB8888 的类型定义和宏展开不发生变化。
- 此步骤不允许通过把 `egui_color_t` 改成 `uint8_t` 来“简化”实现。

## 步骤 2：PFB stride、内存分配和位操作

**目标：** 先把 1-bit 内存模型做正确，这是整个改造最重要的基础。

### 具体任务

1. 增加统一计算接口：
   - `stride_bytes = (width + 7) / 8`；
   - `buffer_size = stride_bytes * height`。
2. 将所有 PFB 分配、双缓冲、静态数组、清零和复制路径改为使用统一尺寸计算。
3. 增加内部 helper：
   - `mono1_get_pixel(buffer, stride, x, y)`；
   - `mono1_set_pixel(buffer, stride, x, y, value)`；
   - 必要时增加矩形区域清零/置位 helper。
4. 位写入使用 read-modify-write，不能覆盖同一字节的其他像素。
5. 处理宽度不是 8 倍数的行尾无效 bit。
6. 处理 PFB 局部区域的局部坐标；不能把屏幕绝对 x 直接用于 PFB 位偏移。
7. 检查 PFB buffer 是否被异步 DMA 使用，确认 buffer 生命周期和 flush 完成时机。

### 必须先通过的测试

- 宽度：1、7、8、9、15、16、17、127、128、129。
- 坐标：x=0、1、7、8、9、15、16，以及最后一个有效像素。
- 高度：1、7、8、9、15、16。
- 对同一个字节内不同 bit 连续置位/清零，确认互不破坏。
- 对非 8 对齐矩形进行绘制，确认相邻像素和相邻行不受影响。

### 交付物

- MONO1 PFB 内存管理代码。
- 独立位操作单元测试。
- PFB 内存占用统计结果。

### 验收标准

- 128×64 全屏 buffer = 1024 bytes。
- 128×8 PFB = 128 bytes。
- 127×8 PFB = 16×8 = 128 bytes。
- 所有边界测试通过，无越界读写。

## 步骤 3：Canvas 基础像素绘制

**目标：** 让 Canvas 能够直接在 MONO1 PFB 上绘制，不再经过 RGB565 像素数组。

### 具体任务

1. 修改 `egui_canvas_t` 的 PFB 成员类型，使用 `egui_pfb_pixel_t`。
2. 在 `egui_canvas_draw_point()` 增加 MONO1 专用分支。
3. 实现颜色到逻辑 ON/OFF 的最小转换，先保证纯黑和纯白正确。
4. 改造 Canvas clear、pixel、horizontal line、vertical line、rectangle 和 filled rectangle。
5. 检查裁剪区域、工作区域和 PFB region 的坐标转换。
6. 检查是否存在绕过 `draw_point` 直接写入 PFB 的基础图元；逐个纳入 MONO1 分支。
7. 对非字节对齐的 x 起点和宽度进行绘制测试。

### 交付物

- MONO1 Canvas 基础绘制路径。
- 点、线、矩形、填充矩形、裁剪的测试图。

### 验收标准

- 所有基础图元在 MONO1 模式下显示正确。
- PFB 区域边缘没有错位、断行或相邻 bit 被破坏。
- 彩色模式绘制输出与步骤 0 基线一致。

## 步骤 4：颜色映射、Alpha 和 Mask

**目标：** 避免颜色、透明度和遮罩代码仍然按 RGB565 的方式操作 1-bit buffer。

### 具体任务

1. 保留现有逻辑颜色 API，新增 MONO1 亮度计算和阈值映射。
2. 定义统一 coverage 表示，建议内部使用 0～255。
3. Alpha=0 时不写入，Alpha=255 时直接写入目标 bit。
4. 中间 Alpha 先使用确定性的阈值量化策略。
5. 将 mask alpha 与对象 alpha 合并成 coverage，再交给 MONO1 像素写入器。
6. 检查圆角、裁剪、图片透明通道、字体 glyph 是否使用同一 coverage 语义。
7. 第二轮再增加 4×4 Bayer 有序抖动；抖动坐标必须使用屏幕绝对坐标，避免 PFB 分块边缘出现图案跳变。

### 交付物

- `egui_color_to_mono1()` / coverage 处理代码。
- Alpha/Mask 测试样例。
- 阈值模式与可选抖动模式的配置说明。

### 验收标准

- 纯黑、纯白映射稳定；中间亮度按阈值规则映射。
- Alpha=0/255 行为正确。
- Mask 和 Alpha 叠加不会把未绘制区域意外清零。
- PFB 分块渲染时抖动图案（若启用）连续一致。

## 步骤 5：常用图元和抗锯齿

**目标：** 让常见绘图 API 在单色模式下可用，并明确高级效果的支持边界。

### 具体任务

1. 按调用链确认点、线、圆、弧、圆角矩形、三角形、椭圆、多边形和贝塞尔曲线最终是否统一经过 Canvas 像素写入。
2. 对绕过统一像素入口的路径增加 MONO1 适配。
3. 将 4×4 AA/HQ AA 的多次颜色混合改成 coverage 累积或 coverage 输出。
4. 先支持阈值量化 AA，再验证可选抖动效果。
5. 对暂时无法正确支持的渐变、阴影或复杂效果明确限制，禁止静默产生错误颜色数据。

### 交付物

- 常用图元 MONO1 测试页。
- 高级效果支持列表（支持 / 降级 / 暂不支持）。

### 验收标准

- 常用图元不崩溃、不越界，边界和裁剪正确。
- AA 路径不调用 RGB565 混色函数处理 MONO1 buffer。
- 不支持的效果有明确降级行为或编译期提示。

## 步骤 6：字体与文本

**目标：** 保证文本渲染是可用的，且不破坏现有字体资源格式。

### 具体任务

1. 盘点字体 glyph 的位深和解码方式（1/2/4/8-bit）。
2. 先验证 1-bit glyph 的直接绘制路径。
3. 将 8-bit glyph alpha 转成 coverage，再写入 MONO1 PFB。
4. 检查透明背景文字、粗体、描边、阴影和字体抗锯齿。
5. 验证 UTF-8 解码、字距、换行、对齐和裁剪逻辑不受影响。
6. 用常见英文、数字、标点和中文字体资源进行测试。

### 交付物

- MONO1 字体渲染测试页。
- 字体格式兼容性列表。

### 验收标准

- 字符没有缺笔、错位、镜像或背景污染。
- 透明背景文字不会清空底下已有图形。
- 字体资源无需整体改成另一种格式即可完成基础显示。

## 步骤 7：图片与资源转换

**目标：** 明确区分图片源格式和 MONO1 framebuffer 格式，保证常见图片能正确显示。

### 具体任务

1. 盘点 RGB565、RGB888/ARGB8888、调色板和 Alpha mask 图片路径。
2. 在读取源像素时转换亮度，不允许把源图片内存直接当成 MONO1 PFB。
3. 调色板图片先查 palette，再计算亮度。
4. Alpha mask 作为 coverage 处理，不作为颜色 bit。
5. 增加可选的 MONO1 原生图片快速 blit；只有 stride、bit order、极性和对齐条件一致时才允许快速复制。
6. 缩放图片先完成源像素采样/亮度计算，再量化为 1 bit。
7. 对 SVG、渐变、QOI/RLE 等资源逐项验证；未支持的格式不得影响基础 MONO1 编译。

### 交付物

- 图片格式支持矩阵。
- 黑白、彩色、透明、调色板和缩放图片测试页。

### 验收标准

- 彩色源图片能按亮度正确显示为黑白。
- 透明图片的透明区域不会被错误绘成背景色。
- 原生 MONO1 快速复制只在格式完全匹配时启用。

## 步骤 8：通用 Display 数据契约

**目标：** 让 GUI 输出的 MONO1 数据对硬件无关，并给驱动一个无歧义的数据接口。

### 具体任务

1. 固定 GUI 内部 PFB 格式：行主序、逐行字节对齐、MSB-first。
2. 明确 `draw_area` 收到的数据是紧凑区域还是带原 PFB stride 的区域；不允许接口两端各自猜测。
3. 明确区域数据的宽、高、stride、逻辑极性和异步生命周期。
4. 若旧 `draw_area` 签名不能表达 stride，优先增加兼容的新接口（例如扩展接口或 display format 描述），不要让彩色端口 ABI 被无意破坏。
5. 增加 Mock Display：不接真实屏幕，将收到的区域数据重新解码成标准 PBM/图片或测试数组。
6. 用 Mock Display 测试非 8 对齐脏区、PFB 小块刷新和整屏刷新。

### 交付物

- MONO1 Display 接口定义和数据布局文档。
- Mock Display 测试驱动。

### 验收标准

- 驱动可以准确知道每行 stride、bit order 和像素语义。
- 对任意区域数据解码后，与 Canvas 预期像素逐点一致。
- 不要求 Canvas 知道 OLED、反射式 LCD 或电子纸的存在。

## 步骤 9：SPI 反射式单色 LCD 后端

**目标：** 将通用 MONO1 区域数据正确转换成目标反射式 LCD 控制器要求的数据，并通过 SPI 刷新。

### 具体任务

1. 根据目标屏幕规格书确认控制器型号、分辨率、RAM 映射、SPI 模式和最大时钟。
2. 确认控制器 RAM 的行列组织、bit 顺序、地址窗口和是否支持局部更新。
3. 确认逻辑黑/白与控制器 RAM bit 的对应关系；不要假设写 1 就是黑或亮。
4. 独立实现控制器初始化、复位、命令/数据切换、CS、SPI 发送和必要延时。
5. 实现 MONO1 row-major 到控制器 native layout 的转换。
6. 实现全屏刷新。
7. 在全屏刷新正确后，再实现脏矩形刷新；如果控制器要求按行、字节或窗口对齐，驱动负责扩大区域并保留未修改像素。
8. 验证屏幕旋转、X/Y 镜像、行列偏移和首末像素。
9. 如使用 DMA，保证 buffer 在 DMA 完成前不被复用，并正确发出 flush complete 通知。

### 交付物

- 独立的 SPI 反射式 LCD port/driver。
- 控制器数据格式说明。
- 全屏、局部刷新和极性测试程序。

### 验收标准

- 测试图案的黑白极性正确。
- 左上角、右上角、左下角、右下角和边界像素位置正确。
- 全屏刷新无错行、反色、镜像和偏移。
- 局部刷新不会破坏更新区域之外的像素。
- SPI/DMA 传输期间没有 PFB 数据被提前复用的问题。

**前置条件：** 此步骤必须取得具体 LCD 控制器型号和规格书。没有控制器信息时，可以完成通用接口和 Mock Display，但不能声称真实屏幕驱动已完成。

## 步骤 10：控件集成、性能和完整回归

**目标：** 确认 MONO1 不只是 Canvas 演示成功，而是 EmbeddedGUI 的实际控件和刷新系统可用。

### 具体任务

1. 运行 HelloSimple、HelloBasic 或仓库中最小 Demo。
2. 逐步验证 Label、Button、Checkbox、Switch、Slider、List、Container、Page 等常用控件。
3. 验证布局、裁剪、滚动、动画和脏矩形刷新。
4. 测量 MONO1 PFB RAM、峰值 RAM、Flash 增量和绘制耗时。
5. 分别构建 RGB565、ARGB8888、MONO1，比较彩色输出基线。
6. 使用静态分析/搜索再次确认没有遗漏按“每像素字节数”计算的代码。
7. 整理已支持、降级支持和暂不支持的功能清单。

### 交付物

- MONO1 Demo。
- 三种色深构建结果和回归报告。
- RAM/Flash/耗时对比。
- 最终使用说明和已知限制。

### 最终验收标准

- MONO1 配置可重复构建。
- 常用控件、文字、图元、图片和刷新流程正常。
- 反射式 LCD 后端全屏和局部刷新正常。
- RGB565 / ARGB8888 与基线无功能回归。
- 所有已知不支持项都有记录，不存在静默错误。

---

## 14.3 每一步交给 AI 的执行规则

为了避免 AI 一次修改过多文件、引入连锁错误，建议每一步都使用下面的工作约束：

1. **先读后改：** 先输出本步骤涉及的实际文件、函数、调用关系和风险，不允许根据猜测直接写代码。
2. **限制修改范围：** 一次只完成当前步骤，不提前改后续模块。
3. **保留彩色路径：** 所有 MONO1 专用逻辑通过明确的编译期分支隔离；公共代码确实需要调整时，必须证明彩色构建行为不变。
4. **先给差异再提交：** 列出修改文件、关键 diff、接口变化和内存影响。
5. **必须实际编译：** 报告编译命令和完整结果；没有运行测试时必须明确标注“未验证”，不能声称通过。
6. **测试先行：** 对位操作、stride、非对齐区域和颜色量化优先增加单元测试。
7. **不虚构硬件：** 未拿到反射式 LCD 控制器型号和数据手册前，只实现通用接口或 Mock 驱动，不编造初始化命令。
8. **每步设置停止点：** 当前步骤验收失败，先修复，不继续叠加下一步改动。

推荐每一步结束时固定输出：

- 本步目标；
- 实际检查的源码文件；
- 修改文件及修改摘要；
- 新增/修改的 API 和宏；
- 编译命令与结果；
- 测试用例与结果；
- 尚未解决的问题；
- 是否满足进入下一步的条件。

## 14.4 推荐 Git 提交拆分

建议至少拆成以下提交，便于定位回归和回滚：

1. `docs: inventory existing pixel and PFB pipeline`
2. `feat: add mono1 config and pixel storage types`
3. `feat: add mono1 PFB stride and bit operations`
4. `feat: add mono1 canvas primitive rendering`
5. `feat: add mono1 color alpha and mask conversion`
6. `feat: support mono1 shapes and antialias coverage`
7. `feat: support mono1 font rendering`
8. `feat: support image conversion to mono1`
9. `feat: add generic mono1 display data interface`
10. `feat: add SPI reflective LCD backend`
11. `test: add mono1 integration and color regression tests`

提交数量可以根据实际代码结构合并，但不要把配置、PFB、Canvas、字体图片和硬件驱动全部塞进一个大提交。

## 14.5 完成定义（Definition of Done）

只有同时满足以下条件，才算完成第一版原生 MONO1 改造：

- [ ] `EGUI_CONFIG_COLOR_DEPTH=1` 是正式支持的构建配置。
- [ ] PFB 实际占用为每像素 1 bit，stride 和区域边界正确。
- [ ] Canvas 基础绘制和常用图元正常。
- [ ] 颜色、Alpha、Mask、字体和常用图片有明确的 MONO1 转换路径。
- [ ] Display 数据接口明确，不依赖某个 OLED 控制器格式。
- [ ] SPI 反射式 LCD 后端能正确全屏刷新和局部刷新（以实际控制器能力为准）。
- [ ] DMA/异步刷新不会提前复用 PFB。
- [ ] RGB565 / ARGB8888 原有模式回归通过。
- [ ] 有可重复运行的测试、Demo 和限制说明。

**开发原则：先完成通用 MONO1 framebuffer 和 Canvas，再完成显示驱动。不要先写屏幕 SPI 驱动，再反过来让 GUI 的内存格式迁就某个控制器。**

---

# 15. 实际落地记录（2026-12-18）

本节不是继续讨论备选方案，而是记录仓库中已经发生的改动。实际工作以本地
`lib/EmbeddedGUI` 1.1.0 源码和 ST7305 384×168 工程为基准；彩色源码中
原本未提交的 `.vscode/settings.json`、`src/task/task_system.cpp` 和原方案文档均被保留。

## 15.1 实际完成范围

当前已经落地一条可独立构建的 MONO1 通路：

```text
View / Widget
    -> 原有 egui_canvas_* 公共接口
    -> depth=1 时编译 egui_canvas_mono1.c
    -> 紧凑 1-bit PFB
    -> egui_mono1_tile_t
    -> st7305_mono1_blit()
    -> ST7305 8064 字节控制器缓存
    -> 阻塞式 SPI 整帧显示
```

图片和字形使用第二条独立资源链路：

```text
离线黑白稿 / PBM / 源图
    -> 主机生成器
    -> 最终 0/1 位数据和校验清单
    -> egui_image_mono1_t 或 raw bit-mode=1 字体
    -> 直接取位、裁剪和最近邻缩放
    -> MONO1 PFB
```

MONO1 固件中没有“读取 RGB565/RGB32，再按亮度变成黑点”的运行时路径。
最终 ELF 符号审计确认没有链接 `egui_image_std_draw_*`、QOI、RLE、TTF、
4-bit Montserrat 字体对象或旧 `blitRgb565()`。

## 15.2 配置和编译入口

实际改动如下：

- `egui_config_validate.h` 接受 `EGUI_CONFIG_COLOR_DEPTH=1`，同时保留 8、16、32
  的原检查。
- `egui_config_default.h` 增加 `EGUI_CONFIG_MONO1_BACKGROUND` 和
  `EGUI_CONFIG_MONO1_DITHER`。当前应用分别配置为 `1` 和 `1`：空白 PFB
  为逻辑亮色，中间 Alpha 使用 16×16 Bayer 有序抖动，从而支持稳定的
  亚像素抗锯齿和单色灰度渐变。
- `egui_common.h` 为 MONO1 定义语义颜色、PFB 字节类型以及尺寸宏：

```c
typedef uint8_t egui_pfb_storage_t;
typedef uint8_t egui_mono_tone_t;

#define EGUI_PFB_STRIDE_BYTES(width) ((((uint32_t)(width)) + 7UL) >> 3)
#define EGUI_PFB_BUFFER_SIZE(width, height) \
    (EGUI_PFB_STRIDE_BYTES(width) * ((uint32_t)(height)))
```

- `egui_color_t` 在 MONO1 下仍保留统一的传参形式，但值域是 paint role。
  黑、白、灰和命名色常量在编译期折叠为 0/1 角色，不保存 RGB565。
- `egui_config_validate.h` 在 MONO1 下明确拒绝 RGB32、RGB565、多 bit Alpha
  图片、QOI、RLE、SVG、图片文件解码、2/4/8-bit 字形、TTF 和打包 PFB
  软件旋转。被禁止的组合不会静默降级成运行时转换。
- `platformio.ini` 增加：

```ini
[platformio]
default_envs = mono1

[env:mono1]
extends = env:adafruit_feather_esp32s3
build_flags =
    ${env:adafruit_feather_esp32s3.build_flags}
    -DEGUI_CONFIG_COLOR_DEPTH=1
```

因此当前默认 `pio run` 构建单色固件；运行
`pio run -e adafruit_feather_esp32s3` 仍构建原 RGB565 固件。

## 15.3 真正按位分配的 PFB 和 Core

实际把 PFB 存储和逻辑颜色拆开，而不是把 `COLOR_DEPTH/8` 改成 1：

- `egui_pfb_storage_t` 进入 Core、PFB manager、初始化接口和临时旋转字段。
- PFB 静态声明改用 `EGUI_PFB_BUFFER_SIZE()`，不再声明
  `width * height` 个 `uint16_t`。
- `egui_pfb_manager_init()` 在 MONO1 下把缓冲区大小设成
  `((width+7)/8)*height`，忽略 `color_bytes` 参数。
- Core 的 tile 容量由“字节数 × 8”恢复为可绘制像素容量；实际 tile
  仍由脏区裁剪决定。
- Core 按实际 tile 尺寸计算清零字节数，不再乘
  `sizeof(egui_color_int_t)`。
- 普通界面保持单缓冲、宽度 384、高度 8。单色 51 FPS 动画自测页使用
  384×168 整屏 PFB，避免每个 8 行瓦片重复执行整棵场景树。8 行 PFB 实际为：

```text
stride = 384 / 8 = 48 字节
buffer = 48 * 8 = 384 字节
```

原 RGB565 PFB 为 384×8×2=6144 字节，GUI PFB 减少 5760 字节。
ST7305 驱动另行持有 8064 字节完整控制器缓存，这部分没有缩减。

`egui_canvas_t` 增加 `storage` 字节视图。旧的 `pfb` 字段及彩色快速路径
只在彩色构建中有效；MONO1 代码不会把 `storage` 强转成颜色数组后逐像素混色。

## 15.4 单色显示数据契约

新增公开描述：

```c
typedef struct egui_mono1_tile
{
    int16_t x;
    int16_t y;
    int16_t width;
    int16_t height;
    uint16_t stride_bytes;
    const uint8_t *data;
} egui_mono1_tile_t;
```

`egui_display_driver_ops_t` 增加独立的 `draw_area_mono1`。MONO1 的 PFB
manager 只调用此回调，不经过原彩色 `draw_area`。数据唯一格式为：

- 行主序；
- 每行按整字节对齐；
- MSB-first，最左像素对应 `0x80`；
- 逻辑 1 为亮/前景，逻辑 0 为暗/背景；
- `stride_bytes` 由实际 tile 宽度推导，局部坐标与屏幕坐标分开。

原彩色 `draw_area`、RGB565 字节交换和 2D 加速结构保持原语义。MONO1 软件
旋转没有伪装成已支持功能，启用
`EGUI_CONFIG_FUNCTION_SOFTWARE_ROTATION_ENABLE` 会直接编译失败。

## 15.5 MONO1 Canvas 与像素写入

新增 `canvas/egui_canvas_mono1.c`，在 `COLOR_DEPTH=1` 时提供原公共
`egui_canvas_*` 符号。实际写入规则如下：

- 首先用 `base_view_work_region` 裁剪屏幕坐标；
- 用 `pfb_location_in_base_view` 转为 tile 局部坐标；
- 行跨度为 `(pfb_region.width+7)/8`；
- 单像素更新使用读改写并保留同字节其他 7 位；
- 完整行段、矩形、圆角矩形、线、圆、弧、椭圆、三角形、多边形和 Bezier
  都进入同一单色像素入口；
- 当前 Alpha 为 0 时保持目标；满 Alpha 直接写角色位；预乘后的中间
  Alpha 在阈值模式下小于 128 时保持目标，在抖动模式下按屏幕绝对坐标
  的 4×4 Bayer 阈值决定是否写角色；
- Mask 仍通过 `mask_point()` 求有效覆盖度，但不会把 mask 数据当作颜色位。

为保护已有彩色实现，线、HQ 线、圆、椭圆、多边形、三角形、渐变、变换和
Bezier 的原源文件在 MONO1 下被条件编译隔离；`egui_canvas.c` 中的颜色快速
函数在 MONO1 下被重命名为私有 `egui_color_impl_*`，公共符号由单色实现提供。
彩色构建仍执行原实现。

当前数值颜色路径只在单色资源之外用于几何绘制。图片和字形不进入任何 RGB
混色、亮度或阈值函数。应用的部分动态矢量配色仍通过原 `ui_color()` 进入
role，这是主题层尚未完全改为显式 tone API 的遗留项，详见 15.11。

## 15.6 原生单色图片和字形格式

新增 `image/egui_image_mono1.h/.c`，资源描述只包含位图数据：

```c
typedef struct egui_image_mono1_info
{
    const uint8_t *data;
    const uint8_t *mask;
    uint16_t width;
    uint16_t height;
    uint16_t stride_bytes;
    uint8_t mode;
} egui_image_mono1_info_t;
```

实现三种模式：

| 模式 | 源位含义 | 绘制结果 |
|---|---|---|
| `EGUI_IMAGE_MONO1_OPAQUE_BINARY` | 0/1 选两个 tone | 所有像素参与，选择 tone 0/1 |
| `EGUI_IMAGE_MONO1_STENCIL` | 1=绘制、0=透明 | 位 1 用调用者 tone 画点，位 0 保持不变 |
| `EGUI_IMAGE_MONO1_MASKED_BINARY` | data + A1 mask | mask=0 透明；mask=1 时按 data 选 tone |

图片接口沿用 `egui_image_api_t`，可直接被现有图片控件调用：

- 原尺寸绘制直接读源位；
- 缩放通过目标坐标映射到源坐标后直接取位，使用最近邻；
- 蒙版只决定是否参与绘制，不保存 2/4/8-bit 灰阶；
- 不读取源 RGB，不做双线性插值，不在固件中生成半色调。

字形继续复用 `egui_font_std` 的排版、UTF-8、间距、裁剪和绘制框架，但 MONO1
只允许 `font_bit_mode=1`、raw codec。原始 1-bit glyph 的位 1 通过
`egui_canvas_draw_point()` 写成单色点，缺失字形不会回退到灰阶字体。

## 15.7 离线资源生成和当前应用资源

### 15.7.1 通用位图生成工具

新增 `tools/mono1_resource_gen.c`，使用标准 C99 和 libc 文件 I/O，输入最终
PBM（P4）黑白稿：

```text
mono1_resource_gen input.pbm output.c resource_name stencil|binary [mask.pbm]
```

它会：

- 检查 PBM 头、尺寸和文件长度；
- stencil 模式离线反转 PBM 的黑位语义；
- 输出 `uint8_t` 最终位数组；
- 输出可直接编入固件的 `egui_image_mono1_t`；
- 生成同名 `.manifest`，记录格式、尺寸、stride、mode 和 FNV-1a 校验值。

生成器只存在于主机工具链，不进入固件。当前固件没有原始彩色图片或运行时
阈值/抖动转换器。

### 15.7.2 天气图标

新增 `tools/generate_mono1_icons.py`，从现有 64×64 透明源图离线生成
`src/gui/resources/mono1_icons.c`：

- 实际生成 61 个 64×64 stencil；
- 每个图标 512 字节，stride=8；
- 亮度/透明度筛选只在 Python 生成阶段发生；
- C 文件只有最终位数据；
- 同时生成带逐资源 FNV-1a 校验值的
  `mono1_icons.manifest`。

MONO1 下 `ui_weather_icon_get()` 和 `ui_weather_icon_get_mask()` 返回这些
stencil；彩色构建仍由原 `icons.c` 返回 RGB565 + Alpha8 资源。

### 15.7.3 拉丁字体

新增 `tools/generate_mono1_fonts.py`，解析仓库内 21 套 4-bit Montserrat
图集并离线生成 `src/gui/resources/mono1_fonts.c`：

- 每个 glyph 按 4-bit 覆盖度是否达到 `8/15` 生成最终 1-bit mask；
- 每个 glyph 独立按位打包，重算 `idx` 和 `size`；
- 输出 `font_bit_mode=1`、`EGUI_FONT_STD_BITMAP_CODEC_RAW` 的
  `egui_font_std_info_t`；
- 保留原公开符号
  `egui_res_font_montserrat_*_4` 以兼容控件和应用调用，但 MONO1 构建中
  这些符号指向原生 1-bit 数据，名称中的 `_4` 只是历史兼容名；
- 生成 `mono1_fonts.manifest`，记录 21 套资源的 1-bit 格式和字节数。

`egui_font.h` 在 MONO1 下不再导出原 4-bit Montserrat 对象。这样既避免
重复符号，也避免 4-bit 字体数据进入最终链接；彩色构建仍导出并使用原对象。

### 15.7.4 中文字体

仓库已有 `data/heiti_1_16.bin`、`heiti_1_18.bin`、`heiti_1_20.bin`。
MONO1 下 `ui_heiti_font.cpp` 只打开这三份 `heiti_1_*` 文件，不再打开
`heiti_4_*`：

- 设备端仍做文件读取、索引查找和字形 RLE/位解码；
- 得到的是文件中预存的最终 1-bit 字形；
- 没有运行时 TTF 灰阶栅格化或 4-bit→1-bit 转换。

### 15.7.5 天空和场景资源

新增 `src/gui/resources/mono1_resources.c`：

- 手写原生 1-bit 云和鸟模板，供 `home_sky_*` 接口使用；
- 手写单色地面、自行车、房屋和火焰位图，保留
  `qoi_scene_grass*`、`qoi_scene_bike*`、`home_camp_*` 的公开资源名；
- MONO1 下 `ui_home_page.cpp` 的场景绘制条件由“仅 RGB565”扩展为
  “RGB565 或 MONO1”，但 MONO1 路径只取得上述原生单色对象；
- 原 RGB565、QOI 和其他彩色资源文件在 MONO1 下不导出对象。

这些场景资源是单色专用简化图，不是由固件转换的彩色原图。复杂彩色主页场景
的最终美术质量仍需要人工重绘和实屏评审。

## 15.8 ST7305 384×168 适配

新增纯 C 的 `include/bsp/st7305_mono1.h` 和 `src/bsp/st7305_mono1.c`，
算法不依赖 Arduino：

```c
void st7305_mono1_blit(uint8_t *ram, uint16_t logical_x, uint16_t logical_y,
                       uint16_t width, uint16_t height,
                       const uint8_t *data, uint16_t stride_bytes);
```

实际映射沿用已经在当前屏幕工程使用的方向关系：

```text
physical_x = 167 - logical_y
physical_y = logical_x
ram_byte   = (physical_y / 2) * 42 + physical_x / 4
ram_bit    = 7 - ((physical_x % 4) * 2 + physical_y % 2)
```

极性也按真实控制器处理：

- EmbeddedGUI 的 tile 逻辑 1 表示亮；
- ST7305 RAM 的 raw bit 1 表示黑色；
- 因此写入 `raw_black = !logical_on`；
- 逻辑全白 tile 会把 ST 缓存写成 `0x00`；
- 逻辑全黑 tile 会把 ST 缓存写成 `0xFF`。

适配器只修改输入逻辑矩形覆盖的控制器位，同一字节中其他位用读改写保留。
当前实现仍写入 `ST7305_2p9_BW_DisplayDriver` 的 8064 字节
`display_buffer`，`display()` 仍执行一次阻塞式整帧 SPI 发送。

`src/gui/egui_port.cpp` 在 MONO1 下把 `draw_area_mono1` 接到新接口，
不再调用 `blitRgb565()`。`ST7305_2p9_BW_DisplayDriver::blitMono1()` 只是
把 C 算法写入私有缓存。由于这张驱动实际采用同步复制，回调返回后 PFB
即可安全复用；当前没有启用 DMA 异步刷屏。

## 15.9 主机测试和固件审计

新增 `test/test_st7305_mono1.c`。测试使用标准 C99 编译 ST 映射模块，不依赖
Arduino 或真实屏幕。已验证：

- 384×168 全量输入对应 42×192=8064 字节 ST RAM；
- 逻辑全亮映射为 ST 全 `0x00`，逻辑全暗映射为全 `0xFF`；
- 四个逻辑角点的字节位置和位掩码；
- 任意 1×1 局部更新只改变一个控制器位；
- 同一字节中的其他 7 位和缓存中其他字节保持不变。

执行命令：

```text
gcc -std=c99 -Wall -Wextra -Werror -Iinclude \
    test/test_st7305_mono1.c src/bsp/st7305_mono1.c -o test_st7305_mono1
test_st7305_mono1
```

结果为：

```text
st7305 native mono1 tests: ok
```

对最终 `firmware.elf` 使用 Xtensa `nm` 审计，结果为：

```text
forbidden_symbols=0 native_symbols=6
```

其中 forbidden 检查覆盖 RGB 图片标准解码、QOI、RLE、TTF、4-bit
Montserrat 资源和旧 RGB565 单色转换函数；native 检查确认
`egui_image_mono1_t_api_table`、单色天气资源、单色 Montserrat 资源和
`st7305_mono1_blit` 已进入镜像。

## 15.10 实际构建结果

实际执行并成功的构建为：

```text
pio run -e mono1
RAM:   35.2% (115240 / 327680 bytes)
Flash: 25.0% (1574921 / 6291456 bytes)

pio run -e adafruit_feather_esp32s3
RAM:   36.9% (121048 / 327680 bytes)
Flash: 39.8% (2502405 / 6291456 bytes)
```

与本次改造前记录的彩色构建相比，彩色 Flash 从 2502373 变为 2502405，
增加 32 字节，主要来自通用核心类型和配置分支；彩色运行 RAM 数值保持
121048 字节。MONO1 相比当前彩色构建减少 5808 字节运行 RAM，其中 GUI PFB
减少 5760 字节，其余来自条件编译后的代码和静态数据差异。

两套固件均由 PlatformIO 成功链接并生成 `firmware.bin`。MONO1 ELF 的
彩色资源符号审计和纯 C ST 映射测试也均通过。

## 15.11 与原方案的偏差和未完成项

本次落地满足“图片、文字资源原生单色，MONO1 不通过运行时 RGB 转换资源”
的核心要求，但没有把原方案中的全部高级能力一次做完。实际状态如下：

| 项目 | 当前实际状态 | 说明 |
|---|---|---|
| `COLOR_DEPTH=1` 构建 | 已完成并验证 | 默认 PlatformIO 环境 |
| 1-bit PFB | 已完成并验证 | 384×8 单缓冲为 384 字节 |
| 通用 MONO 回调 | 已完成 | stride、宽高、数据性质明确 |
| ST7305 极性/旋转/4×2 打包 | 已完成并主机测试 | 未进行实屏目视验证 |
| 原生 1-bit 图片对象 | 已完成 | 三种模式，无 RGB 字段 |
| 原生 1-bit 字形 | 已完成 | 21 套拉丁字体和已有中文 1-bit 字库 |
| 运行时 RGB 资源转换 | 已移除 | 配置校验和 ELF 符号审计双重确认 |
| 基础几何图元 | 已接通 | 使用简化的整数距离/包围盒算法 |
| HQ 抗锯齿和覆盖率累积 | 部分完成 | 当前为阈值/Bayer 点采样，没有完整复刻原 HQ 子像素算法 |
| 渐变 | 降级完成 | 单色构建取起始 tone 作二值填充，不产生灰阶或连续抖动渐变 |
| 阴影、高级 Mask 效果 | 部分完成 | 点写入可应用已有 mask；没有重新实现所有彩色专用批量优化 |
| 图片任意角度旋转 | 未完整完成 | 原尺寸和最近邻缩放可用；当前变换入口忽略角度 |
| 文字旋转 | 未完整完成 | 当前退化为水平文字绘制 |
| 打包 PFB 软件旋转 | 未实现并编译拒绝 | 当前 ST 工程由驱动坐标映射完成方向 |
| 主题色完全语义化 | 部分完成 | 资源已纯单色；应用的动态矢量配色 helper 仍可把旧 RGB 参数折叠为 role |
| 彩色画面逐像素回归 | 未执行 | 已完成彩色全量编译、链接和资源路径未改变检查，没有自动截图 golden 对比 |
| ST7305 实屏 | 未验证 | 已完成构建、映射单元测试和驱动缓存逻辑，不代表实体屏已验收 |
| 局部分级 SPI 更新 | 未实现 | 当前为更新 RAM 缓存后整帧发送 8064 字节 |
| Performance/栈峰值基准 | 未执行 | 尚无 CPU 周期、刷新时间和栈水位对比数据 |

因此，当前版本应称为“可构建、可映射、资源严格原生的 MONO1 第一阶段实现”，
而不是原方案全部高级图元效果和实体屏验收的最终完成版。

## 15.12 后续验收顺序

后续工作不应重新引入运行时彩色资源转换，而应按以下顺序处理剩余项：

1. 将当前 `firmware.bin` 和 `data/heiti_1_*.bin` 烧录到实际 384×168
   ST7305 设备，先验证全白、全黑、四角、棋盘和单像素测试图。
2. 在不改 Canvas 布局的前提下检查中英文文本、天气图标、页面切换和局部
   刷新；发现极性或镜像问题只调整 `st7305_mono1_blit()`，不要反向修改
   MONO1 资源。
3. 为主要文本和图标建立逐字节 golden，再补几何 HQ 覆盖度累积、任意角度
   最近邻旋转和更合理的单色场景美术资源。
4. 将应用矢量主题逐步从旧 `ui_color(rgb)` 改为显式 tone 语义，彻底移除
   theme 层的 RGB→role 依赖。
5. 在硬件稳定后再评估是否把 ST7305 整帧发送改为控制器允许的局部分级写；
   若改为异步 DMA，必须启用完成通知并重新验证 PFB 生命周期。
