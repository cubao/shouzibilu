# 手自笔录 · Android 系统输入法

在 Android 8.0 及以上的手机上离线输入全拼、九种双拼和英文。默认使用自然码。
[键位图和原型](../docs/mobile-keyboard/README.md)记录了四向滑键的取舍。

## 在手机上试写

1. 把 `dist/shouzibilu-android.apk` 复制到手机，用文件管理器打开并安装。
2. 打开「手自笔录」，按「启用键盘」，在系统列表中启用手自笔录。返回后按「切换键盘」选中它。
3. 点「试一试」。在下表的各组中按下，向指定方向滑一小段，松手。最后点空格，应得到「手机」。

| 组 | 方向 | 自然码 |
| --- | --- | --- |
| 78 / UI | ↙ | u |
| GH / BN | ↙ | b |
| JK / M, | ↖ | j |
| 78 / UI | ↘ | i |

- 落指只选组。以落指处为原点，滑出键面也可选。滑回原点、仅点按或被系统取消都不出字。
  默认起滑距离 13 dp，回滑取消半径 7 dp。设置可调整距离、放大镜、按键振动、拼音方案和标点。
- 拼音只显示在键盘上方。横滑候选栏看同页的其他词，点词、滑数字 1–9 或按空格上屏。
  左右键按音节移动，选完前半段可继续选余下的字。上下键或 `[ ]` 翻页。
  回车保留拼音原文，Esc 丢弃拼音。长按退格清空拼音后会停下，重新按才会删除正文。
- 没有拼音时，四个方向键按下即移动，按住 350 ms 后每隔 65 ms 再走一步。
  松手或滑出该键即停。点「中 / EN」或按 ⌘ 再点空格切换中英文。
  Shift、Ctrl、⌘ 和「符」点一次作用于下一键，Caps 连续大写。⌘ 与左右键组合到行首或行尾。
- 在终端或 Vim 中切到英文，Esc、Tab、Ctrl 组合键及方向键交给前台应用。
  Vim 模式由宿主维护。应用对快捷键和光标移动的支持各有不同。
- 密码框固定英文并隐藏放大镜。邮箱、网址、数字、电话和日期框优先英文。
  输入法不请求联网、存储或通讯录权限。仅保存上面的设置，不学习选词、不保存输入历史。
  键盘上的「切换」可随时返回系统输入法列表。

## 构建

使用 JDK 17 或 21，设置 `ANDROID_HOME`，也可以把 `sdk.dir=/绝对路径/Android/sdk`
写入本目录下被 Git 忽略的 `local.properties`。SDK 需要以下组件。

```sh
sdkmanager "platform-tools" "platforms;android-36" "build-tools;35.0.0" \
  "ndk;28.2.13676358" "cmake;3.22.1"
```

在仓库根目录执行以下命令。首次构建由 Gradle Wrapper 下载 Gradle 8.14.3 和 Android Gradle Plugin 8.13.2。
无需 Android Studio、单独安装 Gradle、下载参考项目或重新生成词库。

```sh
make android
# 也可以直接运行
cd android
./gradlew :app:assembleTrial
```

`make android` 将 `android/app/build/outputs/apk/trial/app-trial.apk` 复制到
`dist/shouzibilu-android.apk`。一个 APK 内含 arm64-v8a、armeabi-v7a 和 x86_64。
试用构建关闭 debuggable，使用本机 Android 调试密钥签名，方便个人侧载和覆盖更新。
请保留本机密钥，不要提交密钥。公开发布前应另行配置正式签名，`assembleRelease` 默认不签名。

## 接入方式

- `app/src/main/cpp/CMakeLists.txt` 直接编译仓库内的 `naive_pinyin` 和 `editor/`。
  `bridge.cc` 只把键、预编辑、候选和新增上屏文本跨 JNI 传递。拼音切分、选词、标点由 C++ 处理。
  设置和放大镜从 `np_shuangpin_schemes` 取方案与音节提示。
- Gradle 只打包两份随仓库发布的万象数据，不压缩这两项资源。
  `MobileEngine` 直接查看 APK 中按读音排序的 v3 词典，保存各行的偏移量。
  每次查找沿音节图按前缀二分检索，把当前可达的词条交给同一套匹配器和词格解码器。
  搭配模型损坏时回退到词频排序，词典不可用时保留英文键盘。
- `ImeService` 持有每次输入的会话。词典在后台载入，切换输入框或隐藏键盘时丢弃待处理按键、预编辑和连发定时器。
  宿主保管正文和选择区，输入法不读取周围文本。`FlickKeyboard` 在输入法窗口内绘制放大镜。
- 参考 [msime-android 的 Android 壳层](https://github.com/metasequoiaime/msime-android/tree/2f7544cccee7d550fb95889067c0d714ae452083/app/src/main/java/app/msime/android)。
  查阅了 `core/MsimeInputService.kt` 的会话切换、`ime/EditorGateway.kt` 和 `ime/EditorTraits.kt`
  的编辑器交互、`ime/WindowInsetsRules.kt` 的导航栏处理及 `keyboard/KeyboardView.kt` 的触摸取消。
  键盘、服务、配置和 JNI 独立实现。许可、署名与数据修改说明见 [NOTICE.md](../NOTICE.md)。

## 验证

在仓库根目录运行 `make test android-test`，对比移动端和桌面端的全拼、九套双拼、切分、分数和候选。
设备测试使用 Android 自带的测试框架。在专用模拟器上运行以下命令，替换序列号即可。

```sh
cd android
./gradlew :app:assembleTrial :app:assembleTrialAndroidTest :app:lintTrial
adb -s emulator-5554 install -r app/build/outputs/apk/trial/app-trial.apk
adb -s emulator-5554 install -r -t app/build/outputs/apk/androidTest/trial/app-trial-androidTest.apk
adb -s emulator-5554 shell am instrument -w com.cubao.shouzibilu.test/android.test.InstrumentationTestRunner
```
