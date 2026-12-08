"""把 build.py 生成的 sdkconfig 改成自定义唤醒词（MultiNet 命令词），改完用 idf.py build 增量编译。

小智的 build.py 只支持 ESP-SR 训练好的 WakeNet 唤醒词，每次构建都会把 CONFIG_USE_CUSTOM_WAKE_WORD 重置成 n，
所以每次跑完 build.py 都要再运行一次本脚本：

    python scripts/build.py robot-dog --name robot-dog-ssd1306 --language zh-CN
    python main/boards/robot-dog/use_custom_wake_word.py
    idf.py build

唤醒词用拼音、空格分隔；官方建议 3～5 个字，太短容易误唤醒。
"""

from __future__ import annotations

import argparse
import re
from pathlib import Path

# 这些开关是 Kconfig 的 choice，同一组里只能有一个是 y
_OFF = [
    "CONFIG_WAKE_WORD_DISABLED",
    "CONFIG_USE_ESP_WAKE_WORD",
    "CONFIG_USE_AFE_WAKE_WORD",
    "CONFIG_SR_MN_CN_NONE",
    "CONFIG_SR_MN_CN_MULTINET2_SINGLE_RECOGNITION",
    "CONFIG_SR_MN_CN_MULTINET5_RECOGNITION_QUANT8",
    "CONFIG_SR_MN_CN_MULTINET6_QUANT",
    "CONFIG_SR_MN_CN_MULTINET6_AC_QUANT",
    "CONFIG_SR_MN_CN_MULTINET7_AC_QUANT",
]
_ON = ["CONFIG_USE_CUSTOM_WAKE_WORD", "CONFIG_SR_MN_CN_MULTINET7_QUANT"]


def patch(text: str, word: str, display: str, threshold: int) -> str:
    values = {name: None for name in _OFF}
    values.update({name: "y" for name in _ON})
    values["CONFIG_CUSTOM_WAKE_WORD"] = f'"{word}"'
    values["CONFIG_CUSTOM_WAKE_WORD_DISPLAY"] = f'"{display}"'
    values["CONFIG_CUSTOM_WAKE_WORD_THRESHOLD"] = str(threshold)

    lines = text.splitlines()
    seen = set()
    for i, line in enumerate(lines):
        m = re.match(r"^(?:# )?(CONFIG_[A-Z0-9_]+)(?:=| is not set)", line)
        if m and m.group(1) in values:
            name = m.group(1)
            lines[i] = f"# {name} is not set" if values[name] is None else f"{name}={values[name]}"
            seen.add(name)
    lines += [f"{name}={value}" for name, value in values.items() if name not in seen and value is not None]
    return "\n".join(lines) + "\n"


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--word", default="ni hao shi er", help="唤醒词拼音，空格分隔")
    parser.add_argument("--display", default="你好十二", help="唤醒后发给服务端、开机提示里显示的文字")
    parser.add_argument("--threshold", type=int, default=20, help="1～99，越小越灵敏，误唤醒多就调大")
    parser.add_argument("--sdkconfig", default="sdkconfig")
    args = parser.parse_args()

    path = Path(args.sdkconfig)
    path.write_text(patch(path.read_text(encoding="utf-8"), args.word, args.display, args.threshold), encoding="utf-8")
    print(f"{path}: 唤醒词改成 {args.display}（{args.word}），阈值 {args.threshold}%，用 MultiNet7 中文模型")


if __name__ == "__main__":
    main()
