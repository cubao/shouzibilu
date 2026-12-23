# 手自笔录 (shouzibilu) - naive_pinyin
#
# 常用命令：
#   make test    构建并运行 native 单元测试（日常开发主用）
#   make vim     构建独立终端编辑器 build/native/szvim
#   make native  构建编辑器 + 测试
#   make wasm    构建 WebAssembly 产物（需要 emsdk，见 README）
#   make dict    从水杉官方数据库重建词典
#   make smoke   node 冒烟测试 wasm 产物
#   make clean

ifeq ($(shell uname -s),Darwin)
# 尊重显式指定的 SDK，默认用 xcrun 选出的 macOS SDK。
SDKROOT ?= $(shell xcrun --sdk macosx --show-sdk-path)
export SDKROOT
# Keep the deployment target aligned with Info.plist so binaries built with a
# newer SDK remain usable on the supported macOS versions.
MACOSX_DEPLOYMENT_TARGET ?= 11.0
export MACOSX_DEPLOYMENT_TARGET
VIM_LIBS ?= -framework CoreGraphics
endif

CXX       ?= clang++
CC        ?= cc
CXXFLAGS  ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic
EMXX      ?= em++
EMXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra

NP_DIR       := naive_pinyin
THIRD_PARTY  := third_party
INCLUDES     := -I$(NP_DIR)/include -I$(THIRD_PARTY) -I$(THIRD_PARTY)/mio \
	-I$(THIRD_PARTY)/unordered_dense -I$(THIRD_PARTY)/yyjson \
	-I$(NP_DIR)/src -Ieditor

BUILD        := build
NATIVE_DIR   := $(BUILD)/native
WASM_DIR     := wasm

LIB_SRCS  := $(wildcard $(NP_DIR)/src/*.cc)
EDITOR_SRCS := $(wildcard editor/*.cc)
EDITOR_OBJS := $(patsubst editor/%.cc,$(NATIVE_DIR)/editor_%.o,$(EDITOR_SRCS))
TEST_SRCS := $(wildcard tests/*.cc)

LIB_OBJS  := $(patsubst $(NP_DIR)/src/%.cc,$(NATIVE_DIR)/%.o,$(LIB_SRCS))
TEST_OBJS := $(patsubst tests/%.cc,$(NATIVE_DIR)/test_%.o,$(TEST_SRCS))
YYJSON_NATIVE_OBJ := $(NATIVE_DIR)/yyjson.o

RUN_TESTS := $(NATIVE_DIR)/run_tests
CLI       := $(NATIVE_DIR)/cli

WASM_OUT := $(WASM_DIR)/naive_pinyin.js

# 词典工具（msime 官方词表, 见 tools/build_dict_msime.py 头注）
DICT_OUT   := data/naive_pinyin.dict.txt
MSIME_DICT_VER := dict-v2.1.21
MSIME_DL   := https://github.com/metasequoiaime/msime-dictionary/releases/download/$(MSIME_DICT_VER)

.PHONY: all native test wasm smoke dict lm clean distclean regression cli msime-dict-download lm-download npm npm-test npm-publish e2e demo ziranma web-assets

all: native

native: $(RUN_TESTS) vim

# 单文件终端编辑器。内置词表、紧凑 bigram、双拼和键盘布局，不依赖运行目录。
.PHONY: vim vim-test vim-dist npm-pack npm-dry-run
VIM := $(NATIVE_DIR)/szvim
TTY_SRCS := $(wildcard terminal/*.cc)
TTY_OBJS := $(patsubst terminal/%.cc,$(NATIVE_DIR)/tty_%.o,$(TTY_SRCS))

vim: $(VIM)

VIM_PLATFORM ?= $(shell uname -s | tr A-Z a-z)-$(shell uname -m)
vim-dist: $(VIM)
	mkdir -p dist
	COPYFILE_DISABLE=1 tar -czf dist/szvim-$(VIM_PLATFORM).tar.gz LICENSE NOTICE.md -C $(NATIVE_DIR) szvim

$(NATIVE_DIR)/tty_%.o: terminal/%.cc | $(NATIVE_DIR)
	$(CXX) $(CXXFLAGS) $(INCLUDES) -MMD -MP -c $< -o $@

$(NATIVE_DIR)/resources.o: terminal/resources.S $(DICT_OUT) data/naive_pinyin.bigram.bin data/keyboard-layouts.json | $(NATIVE_DIR)
	$(CXX) -I. -c $< -o $@

$(VIM): $(TTY_OBJS) $(NATIVE_DIR)/resources.o $(filter-out %/editor_bridge.o,$(EDITOR_OBJS)) $(LIB_OBJS) $(YYJSON_NATIVE_OBJ)
	$(CXX) $(CXXFLAGS) $^ $(VIM_LIBS) -o $@

$(YYJSON_NATIVE_OBJ): third_party/yyjson/yyjson.c third_party/yyjson/yyjson.h | $(NATIVE_DIR)
	$(CC) -std=c11 -O2 -I$(THIRD_PARTY)/yyjson -MMD -MP -c $< -o $@

-include $(TTY_OBJS:.o=.d)

vim-test: $(VIM)
	python3 tests/terminal_test.py $(VIM)

$(NATIVE_DIR):
	mkdir -p $@

$(NATIVE_DIR)/%.o: $(NP_DIR)/src/%.cc | $(NATIVE_DIR)
	$(CXX) $(CXXFLAGS) $(INCLUDES) -MMD -MP -c $< -o $@

$(NATIVE_DIR)/editor_%.o: editor/%.cc | $(NATIVE_DIR)
	$(CXX) $(CXXFLAGS) $(INCLUDES) -MMD -MP -c $< -o $@

$(NATIVE_DIR)/test_%.o: tests/%.cc | $(NATIVE_DIR)
	$(CXX) $(CXXFLAGS) $(INCLUDES) -Itests -MMD -MP -c $< -o $@

-include $(LIB_OBJS:.o=.d) $(EDITOR_OBJS:.o=.d) $(TEST_OBJS:.o=.d) $(YYJSON_NATIVE_OBJ:.o=.d)

$(RUN_TESTS): $(LIB_OBJS) $(EDITOR_OBJS) $(TEST_OBJS) $(YYJSON_NATIVE_OBJ)
	$(CXX) $(CXXFLAGS) $^ -o $@

test: $(RUN_TESTS)
	./$(RUN_TESTS)

# 排序质量回归（依赖词典与 cli）
regression: $(CLI) $(DICT_OUT)
	python3 tools/regression.py --cli $(CLI) --dict $(DICT_OUT) --lm data/naive_pinyin.bigram.bin -v

cli: $(CLI)

$(CLI): $(LIB_OBJS) tools/cli.cc $(YYJSON_NATIVE_OBJ)
	$(CXX) $(CXXFLAGS) $(INCLUDES) $^ -o $@

# ---- wasm ----
# 需要 em++ 在 PATH 中：source ../emsdk/emsdk_env.sh
WASM_ESM := $(WASM_DIR)/naive_pinyin.mjs
WASM_OBJS := $(patsubst %.cc,$(BUILD)/em/%.o,$(LIB_SRCS) $(EDITOR_SRCS)) $(BUILD)/em/third_party/yyjson/yyjson.o
WASM_FLAGS := -s EXPORTED_FUNCTIONS='["_np_create","_np_shuangpin_schemes","_np_load_dict","_np_load_lm","_np_load_trigram","_np_query","_np_segment","_np_commit","_np_learn_word","_np_dump_user","_np_destroy","_np_editor_create","_np_editor_step","_np_editor_destroy","_malloc","_free"]' \
	  -s EXPORTED_RUNTIME_METHODS='["ccall","cwrap","UTF8ToString","lengthBytesUTF8","stringToUTF8","HEAPU8"]' \
	  -s MODULARIZE=1 \
	  -s EXPORT_NAME=createNaivePinyin \
	  -s ALLOW_MEMORY_GROWTH=1

wasm: $(WASM_OUT) $(WASM_ESM)
	python3 tools/stamp_build.py index.html

$(BUILD)/em/%.o: %.cc Makefile
	@mkdir -p $(@D)
	$(EMXX) $(EMXXFLAGS) $(INCLUDES) -fexceptions -MMD -MP -c $< -o $@

$(BUILD)/em/third_party/yyjson/yyjson.o: third_party/yyjson/yyjson.c Makefile
	@mkdir -p $(@D)
	$(EMXX) -O2 $(INCLUDES) -x c -std=c11 -MMD -MP -c $< -o $@

-include $(WASM_OBJS:.o=.d)

$(WASM_OUT): $(WASM_OBJS)
	$(EMXX) $(EMXXFLAGS) -fexceptions $^ -o $@ $(WASM_FLAGS) -s ENVIRONMENT=web,node

# 浏览器专用 ESM 胶水不引用 node:fs，和 Pages/Node 共用同一份 wasm。
$(WASM_ESM): $(WASM_OUT)
	@mkdir -p $(BUILD)/web
	$(EMXX) $(EMXXFLAGS) -fexceptions $(WASM_OBJS) -o $(BUILD)/web/naive_pinyin.mjs $(WASM_FLAGS) -s ENVIRONMENT=web -s EXPORT_ES6=1
	cmp $(BUILD)/web/naive_pinyin.wasm $(WASM_DIR)/naive_pinyin.wasm
	cp $(BUILD)/web/naive_pinyin.mjs $@

# WebAssembly 已入库，无 emsdk 的环境也可预览和组装 npm 包。
ifneq ($(shell command -v $(firstword $(EMXX)) 2>/dev/null),)
web-assets: $(WASM_OUT) $(WASM_ESM)
else
web-assets:
	@test -f $(WASM_OUT) && test -f $(WASM_ESM) && test -f $(WASM_DIR)/naive_pinyin.wasm || \
	  { echo 'Missing WASM bundle. Install emsdk and run make wasm.' >&2; exit 1; }
endif

smoke: wasm
	node wasm/smoke_test.js

# 浏览器端到端冒烟（需 playwright 与本机 Chromium; 缺依赖自动 SKIP）
e2e: npm
	node tests/e2e_browser.js

# ---- npm 包 @cubao/naive-pinyin ----
# 组装 npm/ 目录（产物拷入, 静态文件已在库中）, 发布见 README
NPM_DIR := npm
NPM_REGISTRY := https://registry.npmjs.org
NPM_TARBALL = ./dist/cubao-naive-pinyin-$(shell node -p 'require("./npm/package.json").version').tgz
NPM_PUBLISH = npm publish "$(NPM_TARBALL)" --ignore-scripts --access public --registry=$(NPM_REGISTRY)

npm: web-assets $(DICT_OUT) $(WASM_DIR)/ziranma.json data/naive_pinyin.bigram.bin
	cp $(WASM_OUT) $(WASM_ESM) $(WASM_DIR)/naive_pinyin.wasm $(NPM_DIR)/
	cp $(DICT_OUT) $(NPM_DIR)/naive_pinyin.dict.txt
	cp data/naive_pinyin.bigram.bin $(NPM_DIR)/
	cp $(WASM_DIR)/ziranma.json $(NPM_DIR)/
	cp ime-editor.js virtual-keyboard.js LICENSE NOTICE.md $(NPM_DIR)/
	@echo "npm 包已组装: $(NPM_DIR)/ (发布: make npm-publish)"

npm-test: npm
	node $(NPM_DIR)/test.js

npm-pack: npm-test
	mkdir -p dist
	cd $(NPM_DIR) && npm pack --pack-destination ../dist
	@set -eu; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
	  npm install --prefix "$$tmp" --offline --ignore-scripts --no-save --no-audit --no-fund "$(abspath $(NPM_TARBALL))"; \
	  node $(NPM_DIR)/test.js "$$tmp"

# 用同一份已安装验证的压缩包，避免选中 dist/ 中的其他版本或误发到镜像。
npm-dry-run: npm-pack
	$(NPM_PUBLISH) --dry-run

npm-publish: npm-pack
	$(NPM_PUBLISH)

# GitHub Actions 发布远端 dev 的内容。两种包独立发版，普通 push 不发布。
.PHONY: check_releases release_to_pypi release_to_npm
RELEASE_REF := --repo cubao/shouzibilu --ref dev
check_releases:
	gh workflow run wheels.yml $(RELEASE_REF) -f publish=false
	gh workflow run npm.yml $(RELEASE_REF) -f publish=false

release_to_pypi:
	gh workflow run wheels.yml $(RELEASE_REF) -f publish=true

release_to_npm:
	gh workflow run npm.yml $(RELEASE_REF) -f publish=true

# 浏览器 demo（index.html 在仓库根, 与 GitHub Pages 同构; no-store 禁缓存)
demo: web-assets $(DICT_OUT) $(WASM_DIR)/ziranma.json
	python3 tools/serve.py 8000

# ---- macOS 输入法（参考 ../squirrel，复用同一 naive_pinyin 核心）----
# 常用命令：
#   make macos          构建 build/macos/Shouzibilu.app
#   make macos-install  装入 ~/Library/Input Methods 并注册/启用（之后手动选中）
#   make macos-dist     打包 build/macos/Shouzibilu-macos.tar.gz（分发到其它机器）
#   make macos-dmg      打包 build/macos/Shouzibilu-macos.dmg（同上，对普通用户
#                       更友好：目标机双击挂载即见 app；目标机安装步骤见
#                       macos/README.md「安装到其它机器」）
# macOS SDK 默认由上面的 xcrun 选择。
MACOS_BUILD := $(BUILD)/macos
APP_NAME    := Shouzibilu
APP         := $(MACOS_BUILD)/$(APP_NAME).app
DMG         := $(MACOS_BUILD)/$(APP_NAME)-macos.dmg
DMG_STAGE   := $(MACOS_BUILD)/dmg-stage
MACOS_SRCS  := $(wildcard macos/Sources/*.mm)
MACOS_OBJS  := $(patsubst macos/Sources/%.mm,$(MACOS_BUILD)/%.o,$(MACOS_SRCS))
MACOS_CORE  := $(filter-out %/editor_bridge.o,$(EDITOR_OBJS)) $(NATIVE_DIR)/tty_layout.o $(MACOS_BUILD)/layouts.o $(LIB_OBJS) $(YYJSON_NATIVE_OBJ)
MACOS_LIBS  := -framework Cocoa -framework InputMethodKit -framework Carbon -framework CoreText
MACOS_FLAGS := $(CXXFLAGS) -fobjc-arc $(INCLUDES) -Imacos/Sources -Iterminal
MACOS_BIN   := $(APP)/Contents/MacOS/$(APP_NAME)
IM_INSTALL  := $(HOME)/Library/Input Methods

.PHONY: macos macos-install macos-dist macos-dmg macos-test macos-settings macos-settings-test macos-icons

macos: $(APP)
	@echo "已构建 $(APP)"

# Regenerate the checked-in artwork explicitly, outside normal app builds.
macos-icons: tools/gen_macos_icon.m
	mkdir -p $(MACOS_BUILD)
	xcrun clang -fobjc-arc -framework Cocoa -framework CoreText $< -o $(MACOS_BUILD)/gen_icon
	$(MACOS_BUILD)/gen_icon $(MACOS_BUILD)
	iconutil -c icns $(MACOS_BUILD)/icon.iconset -o $(MACOS_BUILD)/icon.icns
	cp $(MACOS_BUILD)/icon.icns $(MACOS_BUILD)/menuicon.pdf macos/

# Use a separate instance even if the system input method is already running.
macos-settings: macos
	open -n "$(abspath $(APP))" --args --settings

# This one intentionally opens a foreground window. Keep macos-test offscreen.
macos-settings-test: macos
	xcrun swift macos/Tests/launch_settings.swift "$(abspath $(MACOS_BIN))"

$(MACOS_BUILD)/%.o: macos/Sources/%.mm | $(NATIVE_DIR)
	mkdir -p $(MACOS_BUILD)
	$(CXX) $(MACOS_FLAGS) -MMD -MP -c $< -o $@

$(MACOS_BUILD)/layouts.o: macos/Layouts.S data/keyboard-layouts.json
	mkdir -p $(MACOS_BUILD)
	$(CXX) -I. -c $< -o $@

-include $(MACOS_OBJS:.o=.d)

$(MACOS_BIN): Makefile $(MACOS_OBJS) $(MACOS_CORE) macos/Info.plist macos/mappings.json macos/icon.icns macos/menuicon.pdf LICENSE NOTICE.md $(DICT_OUT) $(WASM_DIR)/ziranma.json data/naive_pinyin.bigram.bin
	mkdir -p $(APP)/Contents/MacOS $(APP)/Contents/Resources
	$(CXX) $(CXXFLAGS) -fobjc-arc $(MACOS_OBJS) $(MACOS_CORE) -o $@ $(MACOS_LIBS)
	cp macos/Info.plist $(APP)/Contents/Info.plist
	cp LICENSE NOTICE.md $(DICT_OUT) $(WASM_DIR)/ziranma.json macos/mappings.json \
	   macos/icon.icns macos/menuicon.pdf data/naive_pinyin.bigram.bin \
	   $(APP)/Contents/Resources/

$(APP): $(MACOS_BIN)
	codesign --force --deep --sign - $(APP)

# AppKit controls and IMK clients in-process, without registering an input source.
MACOS_TEST := $(MACOS_BUILD)/macos_test
$(MACOS_TEST): $(wildcard macos/Tests/*.mm) $(filter-out $(MACOS_BUILD)/main.o,$(MACOS_OBJS)) $(MACOS_CORE) Makefile
	$(CXX) $(MACOS_FLAGS) -Itests $(filter %.mm %.o,$^) -o $@ $(MACOS_LIBS)

macos-test: macos $(MACOS_TEST)
	$(MACOS_TEST) "$(abspath $(APP))"

# 安装到用户输入法目录并注册。装完后在系统设置或菜单栏选中"手自笔录"。
macos-dist: macos
	tar -czf $(MACOS_BUILD)/$(APP_NAME)-macos.tar.gz -C $(MACOS_BUILD) $(APP_NAME).app
	@echo "已打包 $(MACOS_BUILD)/$(APP_NAME)-macos.tar.gz"

# 打 dmg 安装镜像（UDZO 压缩，约 app 一半大）。里面只放 .app、不放
# /Applications 软链接：app 双击只进 IMK 主循环、不会自装，拖到
# /Applications 完成不了安装；目标机正确步骤是把 app 拷进
# ~/Library/Input Methods 再 --install（见 macos/README.md）。
macos-dmg: macos
	rm -rf $(DMG_STAGE) && mkdir -p $(DMG_STAGE)
	cp -R $(APP) $(DMG_STAGE)/$(APP_NAME).app
	hdiutil create -volname $(APP_NAME) -srcfolder $(DMG_STAGE) \
	  -ov -format UDZO $(DMG)
	@echo "已打包 $(DMG)"
	@echo "目标机安装（详见 macos/README.md「安装到其它机器」）:"
	@echo "  1. 双击挂载 dmg，把 Shouzibilu.app 拷到 ~/Library/Input Methods/"
	@echo "  2. xattr -dr com.apple.quarantine ~/Library/Input\ Methods/Shouzibilu.app"
	@echo "  3. ~/Library/Input\ Methods/Shouzibilu.app/Contents/MacOS/Shouzibilu --install"
	@echo "  4. 系统设置 > 键盘 > 输入法 中添加/选中「手自笔录」"

macos-install: macos
	mkdir -p "$(IM_INSTALL)"
	-"$(IM_INSTALL)/$(APP_NAME).app/Contents/MacOS/$(APP_NAME)" --quit
	rsync -a --delete "$(APP)/" "$(IM_INSTALL)/$(APP_NAME).app/"
	"$(IM_INSTALL)/$(APP_NAME).app/Contents/MacOS/$(APP_NAME)" --install
	"$(IM_INSTALL)/$(APP_NAME).app/Contents/MacOS/$(APP_NAME)" --enable-input-source
	@echo "已安装到 $(IM_INSTALL)/$(APP_NAME).app"
	@echo "下一步: 系统设置 > 键盘 > 输入法 中添加/选中「手自笔录」，或运行:"
	@echo "  '$(IM_INSTALL)/$(APP_NAME).app/Contents/MacOS/$(APP_NAME)' --select-input-source"

# ---- Python 包 ----
.PHONY: pip pip-test
PYTHON ?= python3
pip:
	uv build --python $(PYTHON)

# 只测试这一次构建的 wheel。按包名或版本从 dist/ 解析会复用同版本旧缓存。
pip-test:
	@mkdir -p $(BUILD) dist
	@set -eu; tmp=$$(mktemp -d "$(BUILD)/pip.XXXXXXXX"); \
	  trap 'rm -rf "$$tmp"' EXIT; \
	  uv build --python $(PYTHON) --out-dir "$$tmp"; \
	  uv venv --python $(PYTHON) "$$tmp/env"; \
	  uv pip install --no-cache --no-index --offline --python "$$tmp/env/bin/python" "$$tmp"/*.whl; \
	  "$$tmp/env/bin/python" tests/python_test.py; \
	  "$$tmp/env/bin/python" -m shouzibilu --help; \
	  python3 tests/terminal_test.py "$$tmp/env/bin/szvim"; \
	  cp "$$tmp"/*.whl "$$tmp"/*.tar.gz dist/

# ---- 词典 ----
# 常规构建只依赖已入库的派生文件，干净 checkout 无需下载 SQLite。
dict:
	shasum -a 256 -c tools/msime-dict.sha256
	python3 tools/build_dict_msime.py --db data/msime-pinyin.db --out $(DICT_OUT)

msime-dict-download:
	curl -fsSL --retry 3 -o data/msime-pinyin.db $(MSIME_DL)/msime-pinyin.db
	shasum -a 256 -c tools/msime-dict.sha256


# ---- bigram 语言模型（词格整句解码, 见 README「候选引擎 v2」）----
# data/naive_pinyin.bigram.bin 是已入库的紧凑档（msime 全量表的 |值|>=1.0
# 子集, ~6.4MB, wasm/npm/macOS 共用）。要全量档/重生成时:
#   make lm-download   # 下载 msime 官方 bigram/trigram 全量表到 data/
#   make lm            # 由全量表重新生成紧凑档
lm-download:
	curl -fsSL --retry 3 -o data/msime-bigram.bin $(MSIME_DL)/msime-bigram.bin
	curl -fsSL --retry 3 -o data/msime-trigram.bin $(MSIME_DL)/msime-trigram.bin
	shasum -a 256 -c tools/msime-ngram.sha256

lm:
	shasum -a 256 -c tools/msime-ngram.sha256
	python3 tools/subset_ngram.py \
	  --input data/msime-bigram.bin \
	  --output data/naive_pinyin.bigram.bin --min-abs 1.0

# 修改 ime-editor.js 的布局后，更新独立二进制内置的同一份键位表。
.PHONY: layouts
layouts: | $(NATIVE_DIR)
	node -e 'console.log(JSON.stringify(require("./ime-editor.js").LAYOUTS))' > $(NATIVE_DIR)/keyboard-layouts.json
	cp $(NATIVE_DIR)/keyboard-layouts.json data/keyboard-layouts.json

# 自然码兼容表从 C++ 导出，供已有 npm 用户和 macOS 系统输入法使用。
$(NATIVE_DIR)/gen_ziranma: tools/gen_ziranma.cc $(NATIVE_DIR)/shuangpin.o $(NATIVE_DIR)/syllable.o $(YYJSON_NATIVE_OBJ)
	$(CXX) $(CXXFLAGS) $(INCLUDES) $^ -o $@

ziranma: $(NATIVE_DIR)/gen_ziranma
	$< > $(NATIVE_DIR)/ziranma.json
	cp $(NATIVE_DIR)/ziranma.json $(WASM_DIR)/ziranma.json

$(WASM_DIR)/ziranma.json:
	$(MAKE) ziranma

clean:
	rm -rf $(BUILD)

# 连 wasm 产物一起清(产物已入库供 GitHub Pages 部署, 日常 clean 不动)
distclean: clean
	rm -f $(WASM_OUT) $(WASM_ESM) $(WASM_DIR)/naive_pinyin.wasm
