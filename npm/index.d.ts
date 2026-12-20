// @cubao/naive-pinyin 类型声明
declare module "@cubao/naive-pinyin" {
  export interface Segment {
    key: string;   // 空格分隔的拼音音节
    word: string;  // 该段文本
  }

  export interface Candidate {
    text: string;
    consumed: number;  // 消耗的输入字符数
    score: number;
    segments: Segment[];
  }

  export interface QueryResult {
    input: string;
    candidates: Candidate[];
    error?: string;
  }

  export interface SegmentResult {
    input: string;
    boundaries: number[];  // 组词光标站位（音节 DAG 全边界）
    path: number[];        // 贪心最长边主切分（preedit 显示用）
    error?: string;
  }

  export interface UserFreqEntry {
    pinyin: string;
    word: string;
    count: number;
  }

  export type Shuangpin = "full" | "ziranma" | "xiaohe" | "microsoft" | "sogou" |
    "smartabc" | "jiajia" | "ziguang" | "guobiao" | "shoudao";
  export type KeyboardLayout = Record<string, [string, string]>;
  export interface EngineConfig {
    shuangpin?: Shuangpin | { map: Record<string, string> };
    fuzzy?: [string, string][];
    max_candidates?: number;
    segment_penalty?: number;
    user_boost?: { first?: number; inc?: number; max?: number };
    user_freq?: UserFreqEntry[];
    user_words?: { pinyin: string; word: string; freq?: number }[];
  }

  export class Engine {
    static create(
      config?: EngineConfig,
      dictData?: Uint8Array | ArrayBuffer
    ): Promise<Engine>;
    query(input: string): QueryResult;
    segment(input: string): SegmentResult;
    commit(segments: Segment[]): void;
    learnWord(key: string, word: string): void;
    dumpUser(): UserFreqEntry[];
    /** 加载 bigram 语言模型（MSNG v1 表，可选）；失败返回 false 并保持
     *  无语言模型的 unigram 解码。 */
    loadLm(data: Uint8Array | ArrayBuffer): boolean;
    /** Node 快捷方式：加载包内 naive_pinyin.bigram.bin。 */
    loadBundledLm(): boolean;
    destroy(): void;
  }

  export const ziranma: { shuangpin: { map: Record<string, string> } };
  export function createEngine(
    config?: EngineConfig,
    dictData?: Uint8Array | ArrayBuffer
  ): Promise<Engine>;

  // 浏览器 IME 编辑器（ime-editor.js）：textarea 全键盘接管 + 候选弹窗
  // + 动态词 + 精简 vim。仅在浏览器环境可用。
  export interface ImeKeyDesc {
    key: string;
    code?: string;
    shiftKey?: boolean;
    ctrlKey?: boolean;
  }
  export type Mode = "NORMAL" | "INSERT" | "VISUAL" | "VISUAL LINE" | "VISUAL BLOCK" | "SEARCH" | "COMMAND";
  export interface EditorSettings {
    lineNumbers: boolean;
    expandTab: boolean;
  }
  export interface VimOptions extends Partial<EditorSettings> {
    engine?: Engine;
    config?: EngineConfig;
    assetsBase?: string | URL;
    shuangpin?: Shuangpin;
    ziranma?: boolean;
    lm?: boolean;
    status?: boolean;
    vim?: boolean;
    /** qwerty (default), dvorak, dvorak-mod, colemak or a custom layout. */
    layout?: string | KeyboardLayout;
    keyMode?: "physical" | "letter";
    punctStyle?: "zh" | "tw" | "en";
    pagingKeys?: string | null;
    mappings?: Record<string, string>;
    onSettings?: (settings: EditorSettings) => void;
    onLearn?: () => void;
    onMode?: (mode: Mode, english: boolean) => void;
  }
  export function attachVim(target: HTMLElement | string,
    options?: VimOptions): Promise<ImeEditorInstance & { textarea: HTMLTextAreaElement; dumpUser(): UserFreqEntry[] }>;
  export interface ImeEditorInstance {
    setOption(o: Record<string, unknown>): void;
    onModeChange(fn: (mode: Mode, english: boolean) => void): () => void;
    getSettings(): EditorSettings;
    getSelectionRanges(): [number, number][];
    getMode(): { mode: Mode; english: boolean; composing: boolean };
    focus(): void;
    // 程序注入按键（触屏虚拟键盘走这里）：与物理键盘同一管线
    sendKey(d: ImeKeyDesc): void;
    sendKeyUp(d: ImeKeyDesc): void;
    getLayoutTable(): KeyboardLayout;
    getCaretPixel(markerCh?: string): { x: number; y: number; width: number; lineHeight: number };
    destroy(): void;
  }
  export interface EditorEvent {
    key?: string;
    paste?: string;
    text?: string;
    start?: number;
    end?: number;
    backwards?: boolean;
    cancel?: boolean;
    options?: Pick<VimOptions, "vim" | "punctStyle" | "pagingKeys" | "lineNumbers" | "expandTab" | "mappings">;
  }
  export interface EditorState extends EditorSettings {
    mode: Mode;
    english: boolean;
    /** Only sent when the command changed the text. Positions count UTF-16 units. */
    text?: string;
    cursor: number;
    start: number;
    end: number;
    backwards: boolean;
    /** Half-open UTF-16 offsets, one per row for a visual block. */
    ranges: [number, number][];
    /** Unselected cells inside tabs at the left/right of specific block rows. */
    tabEdges?: Record<number, [number, number]>;
    command: string;
    message: string;
    composition: string;
    caret: number;
    path: number[];
    page: number;
    pages: number;
    items: string[];
    mappingKeys: string[];
    search: string;
    reverse: boolean;
    highlight: string;
    learned: boolean;
  }
  export interface EditorSession {
    step(event: EditorEvent): EditorState;
    destroy(): void;
  }
  export interface ImeEditorApi {
    createSession(getEngine: () => Engine): EditorSession;
    attach(textarea: HTMLTextAreaElement,
      opts: VimOptions & { getEngine: () => Engine; touchCaret?: boolean }): ImeEditorInstance;
    layoutTable(layout: string | KeyboardLayout): KeyboardLayout;
    LAYOUTS: Record<string, KeyboardLayout>;
    DEFAULT_MAPPINGS: Record<string, string>;
  }
  export const imeEditor: ImeEditorApi;

  // 触屏虚拟键盘（virtual-keyboard.js，ime-editor 伴侣）：底部上拉展开，
  // 键面随布局表渲染；Shift/Ctrl sticky 单发；小红点长按放大镜拖光标。
  export interface VirtualKeyboardInstance {
    setEnabled(b: boolean): void;
    refresh(): void;
    isOpen(): boolean;
    destroy(): void;
  }
  export interface VirtualKeyboardApi {
    attach(
      ime: ImeEditorInstance,
      textarea: HTMLTextAreaElement,
      opts?: {
        coarse?: boolean;
        getShuangpinFinals?: () => Record<string, string[]> | null | undefined;
        getShuangpinInitials?: () => Record<string, string> | null | undefined;
      }
    ): VirtualKeyboardInstance;
  }
  export const virtualKeyboard: VirtualKeyboardApi;
}
