# boundary-fwk · 《边境》工具框架

> 缩写 **fwk**（framework）。这里放**进入可维护阶段、可分发**的《边境》(Boundary, UE 4.27.2) 工具。
> 研究、证据与原型（反编译语料、SDK、K2 重写工程、一次性脚本、过程文档）留在
> [boundary-re](https://github.com/feimao000/boundary-re)。

## 两条产品线

### 工具一：开源化 all-in-one（唯一旗舰）

让其他人下载后，能把一个**从未改动过一次的原版《边境》**变成「开源版本」：

- **产物定义（2026-12-20 拍板）**：把游戏本体转换为一个**可用 UE 4.27.2 打开的 UE 工程文件**（`.uproject` 工程：Content 资产 + Source 源码 + 地图），拿到工程的人用 UE 打开即可继续编辑/构建——即「可编辑工程」路线。
- **能改、能加、能删**；同时**支持把开源之后修改过的游戏打包回去**。
- 引擎兼容矩阵：开发验证环境为 UE 4.27.2（同 4.27 系列）；fwk 将列明实测支持的引擎小版本。

### 工具二：服务端 + mod 加载器 + mod 制造器

- **服务端**：本地 / 公网逻辑服（原版客户端可经它进入自建 DS 对局）；
- **mod 加载器**：承载模型 / 动画 / 数据 mod；与 BRT（BoundaryToolbox）等工具联动；
- **mod 制造器**：成品化编辑器——导入模型 / 动画、改数据；对加载器提出更高要求。

## 目录规划（草案，尚未建目录）

```
boundary-fwk/
  boundary-forge/   # 工具一：唯一旗舰 all-in-one（工作名，待定）
  server/           # 工具二：服务端（metaserver + DS 编排/部署）
  modloader/        # 工具二：加载器（BML 后继；与 BRT 的联动写清）
  modmaker/         # 工具二：制造器（BMM 后继；模型/动画导入 + 数据编辑）
  shared/           # 共用：pak 编解码/签名、exe patch、manifest、sdk/schema、asset codec
  docs/             # 用户文档、兼容矩阵、许可证/致谢
  tests/            # 原版指纹校验、round-trip 金测试
```

## 当前状态（2026-12-19）

- **骨架阶段**：本仓库目前只有方向文档；**尚未迁入任何工具**。
- 从 [boundary-re](https://github.com/feimao000/boundary-re)「毕业」的成熟件才会进这里——门槛见
  [`docs/ROADMAP.md`](docs/ROADMAP.md) §4：原版指纹校验 + 可回滚、round-trip 自动化测试、按 build 的兼容矩阵、
  许可证/致谢、可分发包。
- 现在的实际进展（K2 重写、native、资源、关卡……）在 boundary-re 的
  [docs/STATUS.md](https://github.com/feimao000/boundary-re/blob/main/docs/STATUS.md)。

## 相关仓库

| 仓库 | 定位 | 内容 |
|---|---|---|
| [boundary-re](https://github.com/feimao000/boundary-re) | 研究 / 证据 / 原型 | 反编译语料、SDK、K2 重写工程、smoke 测试、一次性脚本、过程文档 |
| **boundary-fwk**（本仓库） | **产品化出口** | 可维护、可分发的工具；用户文档、版本兼容、测试、许可证 |

## 许可

- 本仓库自有代码与文档：MIT（见 [`LICENSE`](LICENSE)）。
- 将来迁入的第三方衍生作品（例如改写自 ProjectRebound 的 metaserver，AGPL-3.0）保留各自许可证，并在对应目录/文档注明。
