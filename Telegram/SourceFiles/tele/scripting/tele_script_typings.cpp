#include "tele/scripting/tele_script_typings.h"
#include "tele/scripting/tele_script_icons.h"

#include "tele/scripting/tele_script_extensions.h"

#include "tele/scripting/tele_script_tl.h"
#include "tele/tele_tl_runtime.h"

#include <QtCore/QDir>
#include <QtCore/QFile>

#include <map>
#include <set>
#include <string>
#include <vector>

namespace Tele::Scripting {
namespace {

using TlRuntime::Combinator;
using TlRuntime::Param;

constexpr auto kTsConfig = R"json({
  "compilerOptions": {
    "target": "ESNext",
    "module": "ESNext",
    "moduleResolution": "Bundler",
    "lib": ["ESNext"],
    "types": [],
    "strict": true,
    "noEmit": true,
    "allowJs": true,
    "allowImportingTsExtensions": true,
    "isolatedModules": true,
    "resolveJsonModule": true,
    "skipLibCheck": true
  }
}
)json";

constexpr auto kHelpers = R"ts(
  interface TlObject {
    _: string
  }

  type RpcMethod = keyof RpcMethods
  type AnyRequest = RpcMethods[RpcMethod]['request']
  type RpcResult<N extends RpcMethod> = RpcMethods[N]['result']

  type AnyUpdate =
    | tl.TypeUpdate
    | tl.RawUpdateShortMessage
    | tl.RawUpdateShortChatMessage
    | tl.RawUpdateShortSentMessage
  type UpdateName = AnyUpdate['_']
  type UpdateOf<N extends UpdateName> = Extract<AnyUpdate, { _: N }>
)ts";

constexpr auto kModule = R"ts(
declare module 'tele' {
  export interface Peers {
    users: tl.TypeUser[]
    chats: tl.TypeChat[]
  }

  type Some<T extends string> = T | `${T}, ${string}`

  export type Grant =
    | 'call'
    | `call(${Some<tl.RpcMethod | `${string}*`>})`
    | 'onUpdate'
    | `onUpdate(${Some<
      tl.UpdateName | 'new_message' | 'edit_message' | 'delete_message'
    >})`
    | 'interceptRpc'
    | `interceptRpc(${Some<tl.RpcMethod | `${string}*`>})`
    | 'interceptUpdate'
    | `interceptUpdate(${Some<tl.UpdateName>})`
    | 'interceptSendMessage'
    | 'account.read'
    | `account.read(${Some<
      'self' | 'peers' | 'messages' | 'dialogs' | 'history' | 'draft' | 'stories' | 'gifts'
    >})`
    | 'account.write'
    | `account.write(${Some<
      | 'send'
      | 'edit'
      | 'delete'
      | 'forward'
      | 'react'
      | 'read'
      | 'typing'
      | 'draft'
      | 'notify'
      | 'stories'
      | 'gifts'
      | 'polls'
    >})`
    | 'fetch'
    | `fetch(${string})`
    | 'clipboard.read'
    | 'clipboard.write'
    | 'openUrl'
    | 'notify'
    | 'interceptLink'
    | 'interceptNotification'
    | 'options'
    | 'scripts'
    | 'files.write'
    | 'app'
    | 'interceptDrop'
    | 'calls'
    | 'accounts'
    | 'unsafe.exec'
    | 'ui.read'
    | 'ui.write'
    | 'display'
    | `display(${Some<'messages' | 'peers' | 'local'>})`
    | 'fs.read'
    | `fs.read(${string})`
    | 'fs.write'
    | `fs.write(${string})`
    | 'unsafe.automate'
    | 'unsafe.disableApiFiltering'
    | 'ai.provide'
    | 'money.read'

  export interface Disposer {
    (): void
    [Symbol.dispose](): void
  }

  export type Listener<N extends tl.UpdateName = tl.UpdateName> = (
    update: tl.UpdateOf<N>,
    peers: Peers,
  ) => unknown
  export type AnyListener = (update: tl.AnyUpdate, peers: Peers) => unknown

  export interface RpcContext<N extends tl.RpcMethod> {
    request: tl.RpcMethods[N]['request']
    readonly method: N
  }
  export type RpcNext<N extends tl.RpcMethod> = (
    request?: tl.RpcMethods[N]['request'],
  ) => Promise<tl.RpcResult<N>>
  export type RpcAnswer<N extends tl.RpcMethod> =
    | tl.RpcResult<N>
    | RpcError
    | void
  export type RpcMiddleware<N extends tl.RpcMethod> = (
    context: RpcContext<N>,
    next: RpcNext<N>,
  ) => RpcAnswer<N> | Promise<RpcAnswer<N>>

  export type UpdateVerdict = 'deliver' | 'drop'
  export interface UpdateContext<U extends tl.AnyUpdate> {
    update: U
  }
  export type UpdateMiddleware<U extends tl.AnyUpdate> = (
    context: UpdateContext<U>,
  ) => UpdateVerdict | Promise<UpdateVerdict>

  export interface PeerInfo {
    id: bigint
    kind: 'user' | 'bot' | 'chat' | 'channel' | 'supergroup'
    name: string
    username?: string
    verified: boolean
    scam: boolean
    fake: boolean
    premium: boolean
    emojiStatus: bigint | null
    color: number
    input: tl.TypeInputPeer
  }

  export interface PeerCache {
    get(
      peer:
        | tl.TypePeer
        | tl.TypeInputPeer
        | tl.TypeInputUser
        | tl.TypeInputChannel
        | bigint
        | number,
    ): PeerInfo | undefined
    resolve(username: string): Promise<PeerInfo | undefined>
    readonly self: PeerInfo
  }

  export type StorageValue =
    | null
    | boolean
    | number
    | string
    | bigint
    | Uint8Array
    | StorageValue[]
    | { [key: string]: StorageValue | undefined }

  export interface Storage {
    get<T extends StorageValue = StorageValue>(key: string): T | undefined
    set(key: string, value: StorageValue | undefined): void
    has(key: string): boolean
    delete(key: string): boolean
    keys(): string[]
    clear(): void
  }

  export interface TextWithEntities {
    text: string
    entities?: tl.TypeMessageEntity[]
  }

  export type InputText = string | TextWithEntities

  export interface TextFormat {
    (
      strings: TemplateStringsArray,
      ...values: (InputText | number | bigint | boolean | null | undefined)[]
    ): Required<TextWithEntities>
    (text: string): Required<TextWithEntities>
  }

  export const md: TextFormat
  export const html: TextFormat

  export type InputPeerLike =
    | bigint
    | number
    | 'me'
    | 'self'
    | (string & {})
    | tl.TypePeer
    | tl.TypeInputPeer
    | tl.TypeInputUser
    | tl.TypeInputChannel
    | tl.TypeUser
    | tl.TypeChat
    | PeerInfo
    | Message

  export type MediaType =
    | 'photo'
    | 'video'
    | 'roundVideo'
    | 'voice'
    | 'music'
    | 'sticker'
    | 'gif'
    | 'document'
    | 'poll'
    | 'contact'
    | 'location'
    | 'venue'
    | 'story'
    | 'giveaway'
    | 'invoice'
    | 'dice'
    | 'webpage'
    | 'game'
    | 'paidMedia'
    | 'todo'
    | 'videoStream'
    | 'widget'
    | 'other'

  export type TypingAction =
    | 'typing'
    | 'cancel'
    | 'recordVideo'
    | 'uploadVideo'
    | 'recordVoice'
    | 'uploadVoice'
    | 'recordRound'
    | 'uploadRound'
    | 'uploadPhoto'
    | 'uploadDocument'
    | 'chooseSticker'
    | 'chooseContact'
    | 'playGame'

  export type Reaction = string | { customEmojiId: bigint | string }

  export interface SendOptions {
    replyTo?: number
    topicId?: number
    silent?: boolean
    scheduleDate?: number | Date
    sendAs?: InputPeerLike
    clearDraft?: boolean
    invertMedia?: boolean
  }

  export interface EditOptions {
    noWebpage?: boolean
    invertMedia?: boolean
    media?: tl.TypeInputMedia
  }

  export interface ForwardOptions {
    silent?: boolean
    scheduleDate?: number | Date
    topicId?: number
    dropAuthor?: boolean
    dropCaption?: boolean
    sendAs?: InputPeerLike
  }

  export interface HistoryOptions {
    limit?: number
    offsetId?: number
    offsetDate?: number | Date
    addOffset?: number
    minId?: number
    maxId?: number
  }

  export interface DialogOptions {
    limit?: number
    folderId?: number
    excludePinned?: boolean
  }

  export interface Dialog {
    raw: tl.RawDialog
    id: bigint
    peer: PeerInfo | null
    lastMessage: Message | null
    unreadCount: number
    pinned: boolean
  }

)ts";

constexpr auto kModuleMore = R"ts(
  export type SendKind = 'text' | 'files' | 'document' | 'photo' | 'forward' | 'inline' | 'rich'

  export interface OutgoingMessage {
    readonly kind: SendKind
    get text(): InputText
    set text(value: InputText)
    readonly chatId: bigint
    readonly chat: PeerInfo
    replyTo: number | null
    silent: boolean
    scheduleDate: number | null
    readonly files?: readonly { name: string, size: number, type: 'photo' | 'video' | 'music' | 'file' }[]
    readonly document?: { id: bigint, name: string, mimeType: string, size: number, sticker: boolean, gif: boolean }
    readonly photo?: { id: bigint }
    readonly forward?: { messages: readonly { chatId: bigint, id: number }[] }
    readonly inline?: { botId: bigint, queryId: bigint, id: string, title: string, description: string }
    readonly rich?: tl.TypeInputRichMessage | null
  }

  export type SendPeerFilter = bigint | 'user' | 'group' | 'channel'

  export interface SendFilter {
    text?: RegExp | boolean
    peer?: SendPeerFilter | SendPeerFilter[]
    kinds?: SendKind | SendKind[] | 'all'
  }

  export type SendVerdict = 'send' | 'drop' | 'local'

  export interface LocalMessageOptions {
    text?: InputText
    from?: InputPeerLike
    out?: boolean
    date?: Date | number
    replyTo?: number | null
    media?: tl.TypeMessageMedia | Message
    action?: tl.TypeMessageAction
    opacity?: number
    persist?: boolean
    raw?: Partial<Omit<tl.RawMessage, '_'>> & Partial<Omit<tl.RawMessageService, '_'>>
  }

  export interface PeerOverride {
    name?: string
    verified?: boolean
    scam?: boolean
    fake?: boolean
    premium?: boolean
    botVerification?: { icon: bigint, description?: string, bot?: bigint } | null
    emojiStatus?: bigint | null
    color?: number
    badge?: string
    hidden?: boolean
    label?: string
    preview?: string
  }

  export interface LocalMessage {
    readonly key: number
    readonly chatId: bigint | null
    readonly persisted: boolean
    readonly opacity: number
    readonly raw: tl.RawMessage | tl.RawMessageService
    readonly message: Message
    edit(changes: Omit<LocalMessageOptions, 'persist'>): Promise<LocalMessage>
    remove(): boolean
  }

  export type SendMiddleware = (context: {
    message: OutgoingMessage
  }) => SendVerdict | Promise<SendVerdict>

  export interface AlertOptions {
    title?: string
    message?: string
    positive?: string
    negative?: string
    neutral?: string
    danger?: boolean
  }

  export type AlertAnswer = 'positive' | 'negative' | 'neutral' | 'dismissed'

  export interface PromptOptions {
    title?: string
    message?: string
    placeholder?: string
    value?: string
    maxLength?: number
    multiline?: boolean
  }

  export interface ChooserOptions {
    title?: string
    items: string[]
    selected?: number | number[]
  }

  export interface UiElement {
    readonly type: 'header' | 'button' | 'check' | 'select' | 'slider' | 'input' | 'separator' | 'item' | 'color' | 'keybind' | 'text' | 'image' | 'progress' | 'peer'
  }

  export interface Page {
    readonly title: string
    invalidate(): void
    dispose(): void
  }

  export interface ToastOptions {
    duration?: number
    button?: { text: string, onClick(): unknown }
  }

  export interface NoticeOptions {
    title?: string
    text: InputText
    tone?: 'info' | 'success' | 'warning' | 'critical'
    buttons?: { text: string, url: string }[]
  }

  export interface WidgetSelector {
    type?: string | RegExp
    name?: string | RegExp
    role?: string
    within?: WidgetSelector
    hidden?: boolean
  }

  export interface Widget {
    readonly id: number
    readonly alive: boolean
    readonly type: string
    readonly role: string
    readonly name: string
    readonly value: string
    readonly description: string
    readonly visible: boolean
    readonly rect: { x: number, y: number, width: number, height: number }
    parent(): Widget | null
    children(): Widget[]
    find(selector: WidgetSelector, limit?: number): Widget[]
    closest(selector: WidgetSelector): Widget | null
    setVisible(visible: boolean): void
    setText(text: string): boolean
    insert(where: 'before' | 'after', page: Page): Disposer
    insertRow(row: { label: string, value: string, index?: number, onClick?(): unknown }): Disposer
    addMenuItem(item: { text: string, icon?: MenuIcon, onClick(): unknown }): Disposer
    click(): boolean
  }

  export interface Widgets {
    roots(): Widget[]
    find(selector: WidgetSelector, limit?: number): Widget[]
    observe(selector: WidgetSelector, callback: (widget: Widget) => unknown): Disposer
  }

  export interface Ui {
    toast(text: string, options?: ToastOptions): void
    notice(notice: string | NoticeOptions): void
    header(text: string): UiElement
    separator(text?: string): UiElement
    button(options: {
      id?: string
      text: string
      value?: string
      subtitle?: string
      onClick(): unknown
    }): UiElement
    check(options: {
      id?: string
      text: string
      checked: boolean
      subtitle?: string
      onChange(checked: boolean): unknown
    }): UiElement
    select(options: {
      id?: string
      text: string
      items: string[]
      selected: number
      subtitle?: string
      onChange(index: number): unknown
    }): UiElement
    slider(options: {
      id?: string
      text?: string
      min: number
      max: number
      step?: number
      value: number
      subtitle?: string
      label?(value: number): string
      onChange(value: number): unknown
    }): UiElement
    input(options: {
      id?: string
      text: string
      value: string
      placeholder?: string
      maxLength?: number
      multiline?: boolean
      subtitle?: string
      onChange(value: string): unknown
    }): UiElement
    item(options: {
      id?: string
      text: string
      icon?: string
      value?: string
      subtitle?: string
      onClick(): unknown
    }): UiElement
    color(options: {
      id?: string
      text: string
      value: string
      subtitle?: string
      onChange(value: string): unknown
    }): UiElement
    keybind(options: {
      id?: string
      text: string
      value: string
      subtitle?: string
      onChange(value: string): unknown
    }): UiElement
    text(options: { id?: string, text: string } | string): UiElement
    image(options: {
      id?: string
      bytes: Uint8Array | ArrayBuffer
      height?: number
      subtitle?: string
      onClick?(): unknown
    }): UiElement
    progress(options: {
      id?: string
      text?: string
      value: number
      subtitle?: string
    }): UiElement
    peer(options: {
      id?: string
      peer: bigint | number | 'me' | PeerInfo
      text?: string
      subtitle?: string
      onClick?(): unknown
    }): UiElement
    settingsPage(options: { title?: string, items(): UiElement[] }): Page
    readonly widgets: Widgets
    registerMenuItem(options: { place: 'main' | 'tray', text: string, emoji?: string, icon?: MenuIcon, onClick(): unknown }): Disposer
    registerSettingsEntry(options: { title: string, emoji?: string, icon?: MenuIcon, page: Page, onClick?(): unknown }): Disposer
    openSection(page: Page): boolean
    openPage(page: Page): void
    dialog(options: AlertOptions): Promise<AlertAnswer>
    prompt(options: PromptOptions): Promise<string | null>
    chooser(options: ChooserOptions & { multiple?: false }): Promise<number | null>
    chooser(options: ChooserOptions & { multiple: true }): Promise<number[] | null>
  }

  export interface CommandContext {
    chat: PeerInfo
    chatId: bigint
    topicId: number | null
    sublistPeerId: bigint | null
    text: string
    setText(text: InputText): void
  }

  export type CommandChats = 'all' | 'private' | 'groups' | 'channels'

  export interface CommandOptions {
    name: string
    description?: string
    args?: string
    chats?: CommandChats | CommandChats[]
    run(
      args: string,
      context: CommandContext,
    ): InputText | void | Promise<InputText | void>
  }

  export interface ActionContext {
    chatId: bigint
    chat: PeerInfo
    topicId: number | null
    sublistPeerId: bigint | null
  }

  export interface MessageActionContext extends ActionContext {
    messageId: number
    text: string
  }

  export interface ActionOptions<C> {
    id: string
    text: string
    icon?: MenuIcon
    onClick(context: C): unknown
    visible?(context: C): boolean
  }

  export interface DeletedMessages {
    chatId: bigint | null
    ids: number[]
    messages: (Message | null)[]
  }

  export interface MessageDecoration {
    text?: InputText
    footer?: InputText
    opacity?: number
    hidden?: boolean
    badge?: string
    buttons?: MessageDecorationButton[][]
  }

  export interface MessageDecorationButton {
    text: string
    onClick(context: { chatId: bigint, messageId: number }): unknown
    style?: 'default' | 'primary' | 'danger'
  }

  export interface PollAnswerState {
    index: number
    text: Required<TextWithEntities>
    voters: number | null
    percent: number | null
    chosen: boolean
    correct: boolean
  }

  export interface PollState {
    id: bigint
    question: Required<TextWithEntities>
    answers: PollAnswerState[]
    totalVoters: number | null
    chosen: number[]
    closed: boolean
    quiz: boolean
    multipleChoice: boolean
    publicVoters: boolean
    closeDate: number | null
    raw: tl.RawMessageMediaPoll
  }

  export interface TodoItemState {
    id: number
    text: Required<TextWithEntities>
    done: boolean
    doneBy: bigint | null
    doneAt: number | null
  }

  export interface TodoState {
    title: Required<TextWithEntities>
    items: TodoItemState[]
    othersCanAppend: boolean
    othersCanComplete: boolean
    raw: tl.RawMessageMediaToDo
  }

  export class Message {
    constructor(raw: tl.TypeMessage)
    readonly raw: tl.TypeMessage
    readonly id: number
    readonly isService: boolean
    readonly date: number
    readonly editDate: number | null
    readonly out: boolean
    readonly silent: boolean
    readonly mentioned: boolean
    readonly post: boolean
    readonly isPinned: boolean
    readonly text: string
    readonly entities: tl.TypeMessageEntity[]
    readonly textWithEntities: Required<TextWithEntities>
    readonly richMessage: tl.TypeRichMessage | null
    readonly media: tl.TypeMessageMedia | null
    readonly mediaType: MediaType | null
    readonly document: tl.RawDocument | null
    readonly photo: tl.RawPhoto | null
    readonly duration: number | null
    readonly groupedId: bigint | null
    readonly forwardedFrom: tl.TypeMessageFwdHeader | null
    readonly viaBotId: bigint | null
    readonly views: number | null
    readonly forwards: number | null
    readonly reactions: tl.TypeMessageReactions | null
    readonly action: tl.TypeMessageAction | null
    readonly replyToMessageId: number | null
    readonly topicId: number | null
    readonly chatId: bigint | null
    readonly senderId: bigint | null
    readonly chat: PeerInfo | null
    readonly sender: PeerInfo | null
    reply(text: InputText, options?: SendOptions & { noWebpage?: boolean }): Promise<Message>
    edit(text: InputText | null, options?: EditOptions): Promise<Message>
    delete(options?: { revoke?: boolean }): Promise<void>
    react(reaction: Reaction | null, options?: { big?: boolean }): Promise<void>
    forward(to: InputPeerLike, options?: ForwardOptions): Promise<Message | null>
    read(): Promise<void>
    readonly poll: PollState | null
    readonly todo: TodoState | null
    vote(answers: number | number[]): Promise<PollState | null>
    retractVote(): Promise<PollState | null>
    refreshPoll(): Promise<PollState>
    closePoll(): Promise<Message>
    toggleTodo(done?: number | number[], undone?: number | number[]): Promise<TodoState | null>
    toJSON(): tl.TypeMessage
  }

)ts";

constexpr auto kModuleTg = R"ts(
  export interface Ui {
    openChat(
      peer: InputPeerLike,
      options?: { message?: number, topic?: number },
    ): Promise<void>
    openProfile(peer: InputPeerLike): Promise<void>
    openSettings(section?: SettingsSection): void
    back(): void
    current(): {
      chatId: bigint | null
      topicId: number | null
      sublistPeerId: bigint | null
      windowActive: boolean
    }
    onChatOpened(
      callback: (opened: { chatId: bigint | null, chat: PeerInfo | null }) => unknown,
    ): Disposer
    openFile(options?: {
      title?: string
      filter?: string
      multiple?: boolean
    }): Promise<{ name: string, path: string, bytes: Uint8Array }[] | null>
    saveFile(
      data: Uint8Array | string,
      options?: { title?: string, filter?: string, name?: string },
    ): Promise<string | null>
  }

  export interface LocalDialog {
    chat: PeerInfo
    unread: number
    unreadMark: boolean
    mentions: number
    reactions: number
    muted: boolean
    pinned: boolean
    archived: boolean
    date: number
    lastMessageId?: number
  }

  export interface UnreadSummary {
    messages: number
    messagesMuted: number
    chats: number
    chatsMuted: number
    marks: number
    mentions: number
    reactions: number
    badge: number
    badgeMuted: boolean
  }

  export interface LocalFolder {
    id: number
    title: string
    emoji: string
    chats: bigint[]
  }

  export interface Local {
    dialogs(options?: { folder?: 'main' | 'archive' | number, limit?: number }): LocalDialog[]
    unread(): UnreadSummary
    folders(): LocalFolder[]
    loaded(): boolean
    draft(chat: InputPeerLike): Promise<Required<TextWithEntities> | undefined>
  }

  export interface NowPlaying {
    type: 'song' | 'voice' | 'video'
    title: string
    performer: string
    duration: number
    position: number
    playing: boolean
    chatId?: bigint
    messageId?: number
    documentId: bigint
  }

  export interface App {
    readonly theme: {
      get(): { dark: boolean }
      setDark(dark: boolean): void
      color(name: string): string | undefined
      setColors(colors: Record<string, string>): Disposer
      onChange(callback: (theme: { dark: boolean }) => unknown): Disposer
    }
    readonly window: {
      setTitle(title: string | null): void
      setBadge(count: number | null): void
      flash(): void
    }
    readonly player: {
      current(): NowPlaying | null
      play(): boolean
      pause(): boolean
      toggle(): boolean
      stop(): boolean
      next(): boolean
      previous(): boolean
      onChange(callback: (playing: NowPlaying | null) => unknown): Disposer
    }
  }

  export interface CallInfo {
    user: PeerInfo
    incoming: boolean
    state: string
    muted: boolean
  }

  export interface Calls {
    current(): CallInfo | null
    answer(): boolean
    hangup(): boolean
    setMuted(muted: boolean): boolean
    start(user: InputPeerLike, options?: { video?: boolean }): Promise<void>
    onChange(callback: (call: CallInfo | null) => unknown): Disposer
  }

  export interface AccountInfo {
    id: bigint
    name: string
    username: string
    active: boolean
    self: boolean
    unread: number
  }

  export interface AccountChange {
    readonly type: 'added' | 'removed' | 'switched'
    readonly id: bigint
  }

  export interface Accounts {
    list(): AccountInfo[]
    switchTo(id: bigint): boolean
    onChange(callback: (change: AccountChange) => unknown): Disposer
  }

  export interface TeleVersion {
    readonly tele: number
    readonly telegram: string
    readonly layer: number
  }

  export interface ExecResult {
    code: number
    crashed: boolean
    stdout: string
    stderr: string
  }

  export interface Unsafe {
    exec(program: string, args?: string[], options?: { cwd?: string, input?: string, timeout?: number }): Promise<ExecResult>
    exec(program: string, args: string[], options: { cwd?: string, detached: true }): Promise<number>
  }

  export interface DropInfo {
    chatId: bigint
    files: { name: string, path: string, size: number }[]
    urls: string[]
    text: string
    image: boolean
  }

  export type DropVerdict = 'accept' | 'drop'

  export type GhostMode = 'default' | 'always' | 'never'

  export interface TeleFeatures {
    readonly ignored: {
      list(): bigint[]
      set(peer: InputPeerLike, ignored: boolean): Promise<void>
    }
    readonly ghost: {
      get(peer: InputPeerLike): Promise<GhostMode | undefined>
      set(peer: InputPeerLike, mode: GhostMode): Promise<void>
      list(): { chatId: bigint, mode: GhostMode }[]
    }
    readonly localNames: {
      list(): { chatId: bigint, name: string }[]
      set(user: InputPeerLike, name: string | null): Promise<void>
    }
  }

  export interface ConnectionInfo {
    state: 'connected' | 'connecting' | 'waiting'
    retryIn?: number
  }

  export type Schedule = { every: number } | { daily: string } | { at: Date | number }

  export interface ScriptRef {
    id: string
    name: string
  }

  export interface ScriptListing extends ScriptRef {
    version: string
    running: boolean
    self: boolean
  }

  export interface HookStats {
    name: string
    calls: number
    total: number
    max: number
  }

  export interface ScriptStats {
    hooks: HookStats[]
    calls: number
    total: number
    lastSlow: { name: string, duration: number, at: number } | null
  }

  export interface Scripts {
    list(): ScriptListing[]
    stats(): ScriptStats
    emit(event: string, data?: unknown, options?: { to?: string }): number
    on(event: string, callback: (data: unknown, from: ScriptRef) => unknown): Disposer
    expose(name: string, handler: (request: { args: unknown[], from: ScriptRef }) => unknown): Disposer
    call<T = unknown>(scriptId: string, name: string, ...args: unknown[]): Promise<T>
  }

  export interface OptionInfo {
    id: string
    name: string
    description: string
    kind: 'toggle' | 'choice' | 'text'
    choices?: string[]
    value: boolean | string
    restartRequired: boolean
    group: 'settings' | 'people' | 'device'
  }

  export interface OptionChange {
    id: string
    value: boolean | string
  }

  export interface Options {
    list(): OptionInfo[]
    get(id: string): OptionInfo | undefined
    set(id: string, value: boolean | string): { restart: boolean }
    onChange(callback: (change: OptionChange) => void): Disposer
    onChange(id: string, callback: (change: OptionChange) => void): Disposer
  }

  export interface Compose {
    get(peer?: InputPeerLike): Promise<{ chatId: bigint, text: Required<TextWithEntities> } | null>
    set(text: InputText, peer?: InputPeerLike): Promise<boolean>
    insert(text: InputText, peer?: InputPeerLike): Promise<boolean>
    onInput(callback: (input: { chatId: bigint, text: string }) => unknown): Disposer
  }

  export type LinkVerdict = 'open' | 'drop' | string
  export type LinkInterceptor = (
    context: { url: string },
  ) => LinkVerdict | null | void | Promise<LinkVerdict | null | void>

  export interface NotificationInfo {
    readonly chatId: bigint
    readonly kind: 'message' | 'reaction' | 'pollVote'
    readonly fromId: bigint | null
    readonly message: Message | null
  }
  export type NotificationVerdict = 'show' | 'drop'

)ts" R"ts(  export interface Tg {
    readonly selfId: bigint
    readonly scriptName: string
    readonly version: TeleVersion
    readonly storage: Storage
    readonly peers: PeerCache
    toast(text: string, options?: ToastOptions): void
    readonly ui: Ui
    notify(title: string, text: string): void
    openUrl(link: string): void
    readonly clipboard: {
      read(): string
      write(text: string): void
    }
    randomId(): bigint
    readonly Message: typeof Message
    resolvePeer(peer: InputPeerLike): Promise<tl.TypeInputPeer>
    resolveUser(peer: InputPeerLike): Promise<tl.TypeInputUser>
    resolveChannel(peer: InputPeerLike): Promise<tl.TypeInputChannel>
    getMe(): Promise<tl.TypeUser>
    getUser(peer: InputPeerLike): Promise<tl.RawUser | null>
    getChat(peer: InputPeerLike): Promise<tl.TypeChat | null>
    getFullUser(peer: InputPeerLike): Promise<tl.users.TypeUserFull>
    getFullChat(peer: InputPeerLike): Promise<tl.messages.TypeChatFull>
    getMessages(peer: InputPeerLike, id: number): Promise<Message | null>
    getMessages(peer: InputPeerLike, ids: number[]): Promise<(Message | null)[]>
    getHistory(peer: InputPeerLike, options?: HistoryOptions): Promise<Message[]>
    iterHistory(
      peer: InputPeerLike,
      options?: HistoryOptions & { batchSize?: number },
    ): AsyncGenerator<Message, void, undefined>
    getDialogs(options?: DialogOptions): Promise<Dialog[]>
    iterDialogs(
      options?: DialogOptions & { batchSize?: number },
    ): AsyncGenerator<Dialog, void, undefined>
    sendMessage(
      peer: InputPeerLike,
      text: InputText,
      options?: SendOptions & { noWebpage?: boolean },
    ): Promise<Message>
    sendMedia(
      peer: InputPeerLike,
      media: tl.TypeInputMedia,
      options?: SendOptions & { caption?: InputText },
    ): Promise<Message>
    editMessage(
      peer: InputPeerLike,
      id: number,
      text: InputText | null,
      options?: EditOptions,
    ): Promise<Message>
    deleteMessages(
      peer: InputPeerLike,
      ids: number | number[],
      options?: { revoke?: boolean },
    ): Promise<void>
    forwardMessages(
      from: InputPeerLike,
      ids: number | number[],
      to: InputPeerLike,
      options?: ForwardOptions,
    ): Promise<Message[]>
    setReaction(
      peer: InputPeerLike,
      id: number,
      reactions: Reaction | Reaction[] | null,
      options?: { big?: boolean, addToRecent?: boolean },
    ): Promise<void>
    readHistory(peer: InputPeerLike, options?: { maxId?: number }): Promise<void>
    sendTyping(
      peer: InputPeerLike,
      action?: TypingAction,
      options?: { topicId?: number },
    ): Promise<void>
    setDraft(
      peer: InputPeerLike,
      text: InputText | null,
      options?: { replyTo?: number, topicId?: number, noWebpage?: boolean },
    ): Promise<void>
    downloadMedia(
      target: Message | tl.TypeMessageMedia | tl.TypePhoto | tl.TypeDocument,
      options?: { signal?: AbortSignal | null },
    ): Promise<Uint8Array>
    downloadMedia(
      target: Message | tl.TypeMessageMedia | tl.TypePhoto | tl.TypeDocument,
      options: { saveTo: 'downloads' | string, signal?: AbortSignal | null },
    ): Promise<string>
    uploadFile(
      data: Uint8Array | string,
      options?: { fileName?: string, signal?: AbortSignal | null },
    ): Promise<tl.TypeInputFile>
    sendFile(
      peer: InputPeerLike,
      data: Uint8Array | string,
      options?: SendOptions & {
        fileName?: string
        mimeType?: string
        asPhoto?: boolean
        forceDocument?: boolean
        caption?: InputText
        signal?: AbortSignal | null
      },
    ): Promise<Message>
    interceptSendMessage(middleware: SendMiddleware): Disposer
    interceptSendMessage(filter: SendFilter, middleware: SendMiddleware): Disposer
    addLocalMessage(chat: InputPeerLike, options?: LocalMessageOptions): Promise<LocalMessage>
    localMessages(): LocalMessage[]
    overridePeer(peer: InputPeerLike, override: PeerOverride | null): Promise<Disposer>
    registerCommand(options: CommandOptions): Disposer
    registerSettings(page: Page): Disposer
    registerMessageAction(options: ActionOptions<MessageActionContext>): Disposer
    registerChatAction(
      options: ActionOptions<ActionContext> & {
        placements?: ('chat' | 'chatRow')[]
      },
    ): Disposer
    registerProfileAction(options: ActionOptions<ActionContext>): Disposer
    onNewMessage(callback: (message: Message) => unknown): Disposer
    onMessageEdited(
      callback: (message: Message, previous: Message | null) => unknown,
    ): Disposer
    decorateMessages(
      decorator: (
        message: Message,
      ) => MessageDecoration | null | void | Promise<MessageDecoration | null | void>,
    ): Disposer
    decorateMessage(
      peer: InputPeerLike,
      id: number,
      decoration: MessageDecoration | null,
    ): Promise<Disposer>
    getCachedMessage(peer: InputPeerLike, id: number): Promise<Message | null>
    readonly compose: Compose
    readonly local: Local
    readonly options: Options
    readonly scripts: Scripts
    readonly app: App
    readonly calls: Calls
    readonly accounts: Accounts
    readonly unsafe: Unsafe
    readonly tele: TeleFeatures
    registerQuickAction(options: {
      emoji: string
      tooltip?: string
      chats?: 'all' | 'private' | 'groups' | 'channels'
      onClick(context: { chatId: bigint, messageId: number }): unknown
    }): Disposer
    interceptDrop(interceptor: (drop: DropInfo) => DropVerdict | void | Promise<DropVerdict | void>): Disposer
    connection(): ConnectionInfo
    onConnectionChange(callback: (connection: ConnectionInfo) => unknown): Disposer
    onWake(callback: (wake: { sleptFor: number }) => unknown): Disposer
    schedule(when: Schedule, callback: (firedAt: Date) => unknown): Disposer
    registerShortcut(keys: string, callback: () => unknown): Disposer
    registerButton(options: {
      place?: 'header' | 'compose'
      icon: string
      tooltip?: string
      chats?: CommandChats | CommandChats[]
      onClick(context: ActionContext): unknown
    }): Disposer
    registerProfileRow(options: {
      label: string
      value(peer: PeerInfo): string | null | void | Promise<string | null | void>
      onClick?(peer: PeerInfo): unknown
    }): Disposer
    interceptLink(interceptor: LinkInterceptor): Disposer
    interceptLink(pattern: RegExp, interceptor: LinkInterceptor): Disposer
    interceptNotification(
      interceptor: (
        notification: NotificationInfo,
      ) => NotificationVerdict | null | void | Promise<NotificationVerdict | null | void>,
    ): Disposer
    onMessageDeleted(callback: (deleted: DeletedMessages) => unknown): Disposer
    call<R extends tl.AnyRequest>(
      request: R,
      options?: { dc?: number, download?: boolean, signal?: AbortSignal | null },
    ): Promise<tl.RpcResult<R['_']>>
    onUpdate<N extends tl.UpdateName>(
      type: N | N[],
      listener: Listener<N>,
    ): Disposer
    onUpdate(type: '*', listener: AnyListener): Disposer
    interceptRpc<N extends tl.RpcMethod>(
      method: N | N[],
      middleware: RpcMiddleware<N>,
    ): Disposer
    interceptRpc(
      method: '*' | `${string}.*` | ('*' | `${string}.*`)[],
      middleware: RpcMiddleware<tl.RpcMethod>,
    ): Disposer
    interceptUpdate<N extends tl.UpdateName>(
      type: N | N[],
      middleware: UpdateMiddleware<tl.UpdateOf<N>>,
    ): Disposer
    interceptUpdate(
      type: '*',
      middleware: UpdateMiddleware<tl.AnyUpdate>,
    ): Disposer
    onUnload(callback: () => void): Disposer
  }

  export type Cleanup = () => void

  export type LocalizedText = string | { readonly [language: string]: string }

  export interface ScriptRequirements {
    tele?: number
  }

  export interface AppTg extends Pick<
    Tg,
    | 'scriptName'
    | 'version'
    | 'storage'
    | 'toast'
    | 'ui'
    | 'openUrl'
    | 'clipboard'
    | 'randomId'
    | 'app'
    | 'options'
    | 'unsafe'
    | 'accounts'
    | 'onWake'
    | 'schedule'
    | 'registerSettings'
    | 'onUnload'
    | 'Message'
  > {
    account(id: bigint): Tg | null
  }

  export interface ScriptDefinitionBase {
    name: LocalizedText
    version?: string
    description?: LocalizedText
    author?: string
    icon?: string
    homepage?: string
    grants?: Grant[]
    requires?: ScriptRequirements
  }

  export interface ScriptDefinition extends ScriptDefinitionBase {
    scope?: 'account'
    setup(this: ScriptDefinition, tg: Tg): void | Cleanup | Promise<void | Cleanup>
  }

  export interface AppScriptDefinition extends ScriptDefinitionBase {
    scope: 'app'
    setup(this: AppScriptDefinition, tg: AppTg): void | Cleanup | Promise<void | Cleanup>
  }

  export function defineScript<T extends AppScriptDefinition>(definition: T): T
  export function defineScript<T extends ScriptDefinition>(definition: T): T
}

type TeleErrorCode =
  | 'not-granted'
  | 'forbidden'
  | 'handle-expired'
  | 'quota-exceeded'
  | 'not-found'
  | 'unsupported'
  | 'stopped'
  | 'timed-out'
  | 'network'
  | 'internal'

declare class TeleError extends Error {
  constructor(code: TeleErrorCode, message: string, grant?: string)
  readonly name: 'TeleError'
  readonly code: TeleErrorCode
  readonly grant?: string
}

declare class RpcError extends Error {
  constructor(code: number, type: string)
  readonly name: 'RpcError'
  readonly code: number
  readonly type: string
  readonly seconds?: number
}

declare function defineScript<T extends import('tele').AppScriptDefinition>(
  definition: T,
): T
declare function defineScript<T extends import('tele').ScriptDefinition>(
  definition: T,
): T

declare var console: {
  log(...data: unknown[]): void
  info(...data: unknown[]): void
  debug(...data: unknown[]): void
  warn(...data: unknown[]): void
  error(...data: unknown[]): void
}
declare function setTimeout(callback: () => void, ms?: number): number
declare function setInterval(callback: () => void, ms?: number): number
declare function clearTimeout(id?: number): void
declare function clearInterval(id?: number): void
declare function queueMicrotask(callback: () => void): void
declare function atob(data: string): string
declare function btoa(data: string): string
declare var performance: { now(): number }

type HashName = 'SHA-1' | 'SHA-256' | 'SHA-384' | 'SHA-512'
type HashAlgorithm = HashName | { name: HashName }
type BufferSource = ArrayBuffer | ArrayBufferView

declare class TextEncoder {
  readonly encoding: 'utf-8'
  encode(input?: string): Uint8Array
}

declare class TextDecoder {
  constructor(label?: string, options?: { fatal?: boolean, ignoreBOM?: boolean })
  readonly encoding: 'utf-8'
  readonly fatal: boolean
  readonly ignoreBOM: boolean
  decode(input?: ArrayBuffer | ArrayBufferView, options?: { stream?: boolean }): string
}

interface Uint8Array {
  toBase64(options?: {
    alphabet?: 'base64' | 'base64url'
    omitPadding?: boolean
  }): string
  toHex(): string
}

interface Uint8ArrayConstructor {
  fromBase64(
    string: string,
    options?: {
      alphabet?: 'base64' | 'base64url'
      lastChunkHandling?: 'loose' | 'strict' | 'stop-before-partial'
    },
  ): Uint8Array
  fromHex(string: string): Uint8Array
}
)ts";

struct Name {
	std::string space;
	std::string base;
};

[[nodiscard]] Name SplitName(std::string_view full) {
	const auto dot = full.rfind('.');
	return (dot == std::string_view::npos)
		? Name{ std::string(), std::string(full) }
		: Name{
			std::string(full.substr(0, dot)),
			std::string(full.substr(dot + 1)),
		};
}

[[nodiscard]] std::string Pascal(std::string_view base) {
	auto result = CamelCase(base);
	if (!result.empty() && result[0] >= 'a' && result[0] <= 'z') {
		result[0] = char(result[0] - 'a' + 'A');
	}
	return result;
}

[[nodiscard]] std::string Path(const std::string &space, std::string name) {
	return space.empty()
		? ("tl." + name)
		: ("tl." + space + '.' + name);
}

[[nodiscard]] std::string RawName(const Combinator &combinator) {
	return "Raw"
		+ Pascal(SplitName(combinator.name).base)
		+ (combinator.method ? "Request" : "");
}

[[nodiscard]] std::string RawPath(const Combinator &combinator) {
	return Path(SplitName(combinator.name).space, RawName(combinator));
}

[[nodiscard]] std::string TypeName(std::string_view type) {
	return "Type" + Pascal(SplitName(type).base);
}

[[nodiscard]] std::string TypePath(std::string_view type) {
	return Path(SplitName(type).space, TypeName(type));
}

[[nodiscard]] bool IsIdentifier(std::string_view name) {
	if (name.empty() || (name[0] >= '0' && name[0] <= '9')) {
		return false;
	}
	for (const auto ch : name) {
		const auto ok = (ch >= 'a' && ch <= 'z')
			|| (ch >= 'A' && ch <= 'Z')
			|| (ch >= '0' && ch <= '9')
			|| ch == '_'
			|| ch == '$';
		if (!ok) {
			return false;
		}
	}
	return true;
}

class Generator final {
public:
	explicit Generator(const TlRuntime::Schema &schema) : _schema(schema) {
	}

	[[nodiscard]] QByteArray generate();

private:
	[[nodiscard]] std::string ts(std::string_view type) const;
	[[nodiscard]] std::string result(const Combinator &method) const;
	[[nodiscard]] std::string object(const Combinator &combinator) const;
	[[nodiscard]] std::string field(const Param &param) const;

	const TlRuntime::Schema &_schema;

};

std::string Generator::ts(std::string_view type) const {
	if (type == "int" || type == "double") {
		return "number";
	} else if (type == "long") {
		return "bigint";
	} else if (type == "string") {
		return "string";
	} else if (type == "bytes" || type == "int128" || type == "int256") {
		return "Uint8Array";
	} else if (type == "Bool" || type == "true") {
		return "boolean";
	} else if (type.starts_with('!') || type == "X" || type == "Object") {
		return "tl.TlObject";
	} else if (type.size() > 8
		&& (type.starts_with("Vector<") || type.starts_with("vector<"))
		&& type.back() == '>') {
		return ts(type.substr(7, type.size() - 8)) + "[]";
	} else if (type.starts_with('%')) {
		const auto list = _schema.constructorsOf(type.substr(1));
		return (list.size() == 1) ? RawPath(*list.front()) : "tl.TlObject";
	}
	const auto base = SplitName(type).base;
	if (!base.empty() && base[0] >= 'a' && base[0] <= 'z') {
		const auto combinator = _schema.constructor(type);
		return combinator ? RawPath(*combinator) : "tl.TlObject";
	} else if (_schema.constructorsOf(type).empty()) {
		return "tl.TlObject";
	}
	return TypePath(type);
}

std::string Generator::result(const Combinator &method) const {
	return (method.type == "X") ? "unknown" : ts(method.type);
}

std::string Generator::field(const Param &param) const {
	if (param.type == "#") {
		return std::string();
	}
	const auto name = CamelCase(param.name);
	const auto key = IsIdentifier(name) ? name : ('\'' + name + '\'');
	if (param.type == "true") {
		return key + "?: boolean";
	}
	return key + ((param.flagBit >= 0) ? "?: " : ": ") + ts(param.type);
}

std::string Generator::object(const Combinator &combinator) const {
	const auto indent = SplitName(combinator.name).space.empty()
		? std::string("  ")
		: std::string("    ");
	auto result = indent + "interface " + RawName(combinator) + " {\n";
	result += indent + "  _: '" + combinator.name + "'\n";
	for (const auto &param : combinator.params) {
		if (auto line = field(param); !line.empty()) {
			result += indent + "  " + line + '\n';
		}
	}
	result += indent + "}\n";
	return result;
}

QByteArray Generator::generate() {
	auto spaces = std::map<std::string, std::string>();
	auto types = std::vector<std::string>();
	auto seenTypes = std::set<std::string, std::less<>>();
	auto methods = std::string();
	for (const auto &combinator : _schema.list()) {
		const auto space = SplitName(combinator.name).space;
		spaces[space] += object(combinator);
		if (combinator.method) {
			methods += "    '" + combinator.name + "': {\n"
				+ "      request: " + RawPath(combinator) + '\n'
				+ "      result: " + result(combinator) + '\n'
				+ "    }\n";
		} else if (seenTypes.emplace(combinator.type).second) {
			types.push_back(combinator.type);
		}
	}
	for (const auto &type : types) {
		const auto space = SplitName(type).space;
		const auto indent = space.empty()
			? std::string("  ")
			: std::string("    ");
		auto line = indent + "type " + TypeName(type) + " =\n";
		for (const auto constructor : _schema.constructorsOf(type)) {
			line += indent + "  | " + RawPath(*constructor) + '\n';
		}
		spaces[SplitName(type).space] += line;
	}
	auto out = std::string("// tele.d.ts for layer ")
		+ std::to_string(MTP::details::kCurrentLayer)
		+ ", generated by tele from the schema it speaks. "
		+ "tele rewrites this file, don't edit it.\n\n"
		+ "declare namespace tl {\n";
	out += kHelpers;
	out += "\n  interface RpcMethods {\n" + methods + "  }\n\n";
	if (const auto i = spaces.find(std::string()); i != end(spaces)) {
		out += i->second;
	}
	for (const auto &[space, body] : spaces) {
		if (!space.empty()) {
			out += "\n  namespace " + space + " {\n" + body + "  }\n";
		}
	}
	out += "}\n";
	out += kModule;
	out += kModuleMore;
	out += kModuleTg;
	out += MenuIconTypings();
	out += ExtensionTypings();
	return QByteArray::fromStdString(out);
}

} // namespace

const QByteArray &Typings() {
	static const auto result = Generator(TlRuntime::BundledSchema())
		.generate();
	return result;
}

void WriteTypings(const QString &folder) {
	const auto dir = QDir(folder);
	if (!dir.exists()) {
		return;
	}
	const auto &content = Typings();
	auto typings = QFile(dir.filePath(u"tele.d.ts"_q));
	if (!typings.open(QIODevice::ReadOnly) || typings.readAll() != content) {
		typings.close();
		if (typings.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
			typings.write(content);
		}
	}
	auto config = QFile(dir.filePath(u"tsconfig.json"_q));
	if (!config.exists() && config.open(QIODevice::WriteOnly)) {
		config.write(kTsConfig);
	}
}

} // namespace Tele::Scripting
