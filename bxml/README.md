# EGEBinaryXML：EGE `Bxml` 编解码

纯 C++20 静态库，无第三方依赖，不需要原库、平台 SDK 或 `wchar_t` 的特定位宽。父工程用 `add_subdirectory(bxml)` 和 `target_link_libraries(你的目标 PRIVATE EGEBinaryXML)`。也可独立配置 `cmake -S bxml -B <构建目录> -DBUILD_TESTING=ON`，构建后运行 `ctest --test-dir <构建目录> --output-on-failure`。

```cpp
#include <EGEBinaryXML.h>

auto bytes = EGE::BinaryXMLFile::Encode("<root id='001'><child/></root>");
if (EGE::BinaryXMLFile::IsBinaryXML(bytes)) {
    std::string xml = EGE::BinaryXMLFile::Decode(bytes); // UTF-8，无 BOM
    // 使用方可以交给 tinyxml2::XMLDocument::Parse(xml.data(), xml.size())。
}
```

`IsBinaryXML` 只认大小写敏感的四字节签名，不代表文件有效。`Decode` 要求恰好一个完整文件。格式错误、超限或不支持的输入抛出 `std::runtime_error` 的派生类。

## 格式证据

主证据是用户提供的 `libege.core.android.so`，SHA-256 `18b49eb4b87bb85070be0a8262e8038329874b51147a922e58d6615aeb988ae4`。下列地址为该 ELF 的虚拟地址，去掉 Thumb 状态位，并非文件偏移。对照源码为 `upstream/Source/Engine/FileParser/BinaryXMLFile.{h,cpp}` 和 `upstream/Include/Platform/Variable.h`（许可见 `LICENSE.upstream`）。**两版同签名但属性布局不同，不能直接照搬上游。**

| 位置 | 读写两侧可核对的内容 |
|---|---|
| `BinaryXMLFile::LoadFromStream` 0xa5103c，`WriteBXML2Stream` 0xa5081c，`BuildHeaderInfo` 0xa50d70 | 小端 `0x6c6d7842` 即 `Bxml`。后接 8 字节：值模式、编码、字符串/属性/元素索引模式各一字节、3 字节保留。默认前五字节 `00 02 02 02 02`。读入顺序是字符串、属性、元素，再从元素 0 沿父链找根。 |
| `ReadStringIndexFromStream` 0xa4d6f0，属性 0xa4d7d0，元素 0xa4def0 | 三种索引宽度独立；模式 0/1/2 分别是有符号 8/16/32 位，链接的 `-1` 表示空。名字、文本和字符串值必须引用池内项，空字符串也占一个索引。 |
| `BinaryXMLStringTableReader::LoadFromStream` 0xa4ccc8；上游 cpp:23–108、147–215 | `u32` UTF-16 码元总数（含每个 NUL）。编码 2 直接跟 UTF-16LE 池；编码 0 另跟 `u32` 字节数和 NUL 分隔的字节池。池结束后向上对齐到 4 字节。此库 `Platform::AnsiToUtf16` 0xb18084 经 0xd0be68 跳到 `anyPlatformString::Utf8ToUtf16` 0xb1b680，故按 UTF-8 处理编码 0，不猜测 GBK/系统代码页。编码 1 不在本读取函数支持范围。 |
| `BinaryXMLAttribute::ReadAttribute` 0xa4d470；上游 `Variable.h`:13–37、cpp:229–340 | 属性数 `u32`。各项先是名字索引和 `u32` 类型，再是对应长度的值，无逐项填充。支持 bool（1 字节）、有/无符号 8/16/32 位整数、float、double、WSTRING（字符串索引）；不把枚举中出现但读函数不处理的 64 位整数当作支持。 |
| `BinaryXMLAttribute::LoadFromStream` 0xa4d83c、`PrevAttribute`/`NextAttribute` 0xa4d928/0xa4d92c、`WriteAttributes2Stream` 0xa50608 | **原库**在每个属性值后还读写上一个、下一个属性索引，对应内存偏移 `+0x18`、`+0x1c`。 |
| `BinaryXMLElement::LoadFromStream` 0xa4ebf8、`FirstAttribute` 0xa4f408、元素访问器 0xa4f2f4–0xa4f304、`WriteElements2Stream` 0xa5069c | 元素数 `u32`。**原库**每项依次为名字、文本、首属性、父、前兄弟、后兄弟、首子元素，共七个索引。末子元素为推导值，不占文件字段。 |
| 上游 cpp:342–352、520–543、1768–1818 | **MIT 版**属性无前后链接，元素中首属性位置改为 `u32` 数量及相应的属性索引列表。实现先按原库读记录，仅当记录尺寸/字段检查失败才回退到此布局；无版本位，不用指针顺序猜树形。 |

**验证与可信度**：以上原库布局有读写指令交叉证据。另在 scratch 用 Unicorn 隔离执行了原库 `LoadFromStream` 及字符串、属性、元素读取代码：手工构造的 93 字节混合宽度样本（见 `tests/BinaryXMLTests.cpp` 的 `compact`，根索引 1）和本编码器生成的 200 字节 UTF-16LE 样本均返回成功、消费完整，核对了根、父子、兄弟、双向属性链接和值。模拟中流读/对齐、内存分配、字符串指针数组追加等由测试桩提供，非整库运行，也未使用实际资源文件。另用 scratch 中的 tinyxml2 对输出做过 DOM 验证。两项仅作独立交叉验证，不是库或 CTest 的依赖。没有证据表明所有历史版本都兼容。

## 实现边界及差异

- 解码保留元素、属性的链接顺序，先写元素文本再写子树。空叶节点用 `/>`，不补缩进；按 XML 1.0 校验字符与名称，转义特殊字符。数字用 `std::to_chars`，布尔为 `true/false`，拒绝非有限浮点数。无法从类型值反推原 XML 的进制、精度、颜色或空白风格。
- 区别于原读函数，要求单根、无环、父/前驱一致、所有元素及属性恰好归属一次、属性名不重复、无尾随数据；忽略保留字节和对齐填充的具体值。原库 `LoadXMLAttributes` 0xa4fdb0–0xa4fdb4 与上游 cpp:1473–1476 均拒绝属性总数为零；此处允许空表以表示 `<empty/>`。**完全无属性的编码结果是本实现扩展，原库不能加载**；如需原库互通，文档中至少需有一个实际属性。
- 编码目标是原库链表布局，使用去重排序的 UTF-16LE 池和 32 位索引；属性全写 WSTRING，避免把 `001`、`true` 等词法值自动改写。没有重现原正则推型、指针排序或任意原始字节逐位往返。
- 编码输入为 UTF-8 XML 子集：可有 BOM、XML 1.0 声明、注释、CDATA、五种预定义实体、数字引用。声明及注释不入池；CDATA 合并到文本；按 XML 规则处理换行与属性字面空白。每个元素只能表达首个子元素前的文本，子元素后的排版空白忽略，其他尾文本和尾 CDATA 拒绝。拒绝 DTD、自定义实体、其他处理指令，不解析命名空间语义。
- 解码输入、输出及编码二进制各限 64 MiB；编码 XML 输入限 8 MiB。最多 16,777,216 个 UTF-16 码元、524,288 个字符串、524,288 个属性、262,144 个元素、单元素 4,096 个属性、含根深度 128。先检查剩余字节与计数再分配记录，输出逐段限长，避免重复引用大字符串导致无界展开。
