# rysatoの実装手順とファイル一覧

最初に、`HttpRequest`へ分割したGETを渡し、1件の要求が完成することを確かめる。続いて設定を読み込み、HTTP応答を組み立て、静的ファイル1件を配信する。GETがブラウザや`curl`で通った時点で、エラーページ・一覧・DELETE・アップロード・CGIを順に増やす。

この順番はrysatoが手元でコードを書く順番。チームの結合では、tasugiyaが早く待ち受けを始められるよう、最小構成の`ConfigParser`と公開getterを先に共有する。HTTP解析の単体確認は、ソケットや設定の実装と独立して進められる。[チームの結合順](../Requirements.md#実装順序) · [実装の始め方](../reports/06_implementation_guide.md)

最初に作るのは `include/http/HttpRequest.hpp`、`src/http/HttpRequest.cpp`、`tests/unit/http_request_test.cpp` の3ファイル。パスはリポジトリのルートを基準とする。全体の配置と共有ヘッダーは[ディレクトリ構成](#project-layout)を参照する。

| 順番 | 作業 | 次に進める状態 |
|---|---|---|
| [1](#step-request) | GETの要求行とヘッダー | 文字列だけで分割受信と早期拒否を確認できる |
| [2](#step-config) | Configのデータ型、設定解析、検証 | 正常な設定を公開getterで参照でき、不正なら起動に渡らない |
| [3](#step-response) | HTTP応答の基本形 | ステータス、ヘッダー、本文のバイト数が一致する |
| [4](#step-router) | Routerと小さな静的GETの結合 | `curl`で設定先のファイルを取得できる |
| [5](#step-error-page) | 内蔵・カスタムエラーページ | 元のエラーを保って本文を確定できる |
| [6](#step-directory-delete) | ディレクトリGET、リダイレクト、DELETE | 各機能の優先順位と副作用を確認できる |
| [7](#step-request-body) | 固定長本文とchunked復号 | 断片からバイナリ本文を復元し、超過を早く拒否できる |
| [8](#step-upload) | multipartアップロード | 保存完了後に200が返り、失敗時の途中ファイルを回収できる |
| [9](#step-cgi) | CGI要求生成、出力解析、プロセス側との結合 | GETとPOSTを実行でき、異常時も他の接続が進む |
| [10](#step-review) | Linuxでの結合試験と提出準備 | 評価項目を設定・リクエスト・期待結果と一緒に再現できる |

<a id="project-layout"></a>

## ディレクトリ構成

`include/`と`src/`の直下を機能ごとに一段だけ分け、ヘッダーと実装の相対パスを揃える。例えば、`include/net/Client.hpp`の実装は`src/net/Client.cpp`で見つかる。設定、HTTP、ネットワークはそれぞれ独立して着手でき、両担当が参照するヘッダーの場所も予測できる。下の構成は完成時の作業案。各ディレクトリは最初にファイルを追加する段階で作る。

| ディレクトリ | 主なファイル | 役割 |
|---|---|---|
| `include/config/`、`src/config/` | `Config`、`ServerConfig`、`LocationConfig`、`ConfigParser`の`.hpp`と`.cpp` | rysato。起動時の設定解析と読み取り専用の設定値。 |
| `include/http/`、`src/http/` | `HttpRequest`、`HttpResponse`、`Router`の`.hpp`と`.cpp`。後半で`RouterUpload.cpp`、`RouterCgiRequest.cpp`、`RouterCgiOutput.cpp`を追加 | rysato。HTTPの解析、応答生成、処理の選択。 |
| `include/net/`、`src/net/` | `ServerSocket`、`EventLoop`、`Client`の`.hpp`と`.cpp`、`ConnectionInfo.hpp` | tasugiya。待ち受け、接続、単一のpoll、ソケットの入出力。 |
| `include/tasks/`、`src/tasks/` | `FileReadTask`、`FileWriteTask`、`AutoindexTask`の`.hpp`と`.cpp`、`FileTaskRequests.hpp` | Clientが所有する処理単位。Routerが渡す指示と、各周の進行・資源回収を扱う。 |
| `include/cgi/`、`src/cgi/` | `CgiExecutor`、`CgiProcess`の`.hpp`と`.cpp`、`CgiTypes.hpp` | CGIのプロセスとパイプの管理、およびHTTP側と受け渡すデータ型。 |
| `include/log/`、`src/log/` | `Logger.hpp`、`Logger.cpp` | 共通のログ出力。ステータス文言は`HttpResponse.cpp`、静的ファイルのMIME表は`Router.cpp`に置く。 |
| `src/`直下、リポジトリ直下 | `src/main.cpp`、`Makefile` | 起動時にConfigとEventLoopを組み立て、`webserv`をビルドする。 |
| `conf/`、`www/` | `conf/default.conf`とデモ用設定。`www/site1/`、`www/errors/`、`www/cgi/`のデモファイル | 実行時に読む設定と、評価で使うページ・CGIスクリプト。アップロード先は実行時データとして`var/uploads/`を用意し、試験で作ったファイルは提出用のデモに混ぜない。 |
| `tests/unit/`、`tests/integration/`、`tests/fixtures/` | 単体テスト、サーバーを起動して行う結合テスト、読み取り用の固定データ | 単体テストの`main()`を製品のビルドから外す。削除・上書き・保存の試験対象はテストごとに一時ディレクトリに作る。 |

### 共有ヘッダーの置き場所

| ヘッダー | 置く型 | 主な参照元 |
|---|---|---|
| `net/ConnectionInfo.hpp` | `ConnectionInfo` | EventLoopが接続情報を取得し、Clientが保持してRouterへ渡す。 |
| `tasks/FileTaskRequests.hpp` | `FileReadRequest`、`FileWriteRequest`、`AutoindexRequest` | Routerと`HttpResponse`が指示を作り、Clientが対応するタスクへ渡す。 |
| `cgi/CgiTypes.hpp` | `CgiRequest`、`CgiResult` | Routerが実行指示を作り、プロセス側が結果をHTTP側へ返す。 |
| `http/Router.hpp` | `Router`、`RouteResult` | ClientがRouterを呼び出し、返却値から有効な出力を選ぶ。 |

共有データ型のヘッダーには、その型が使う標準ヘッダーだけを含める。例えば`CgiExecutor`は`CgiRequest`を使うときに`Router.hpp`を読み込む必要がない。クラスのヘッダーでは、参照やポインターの型は前方宣言し、値メンバーの型は定義をincludeする。`Client.hpp`が`HttpRequest`や各タスクの定義をincludeするのは、それらを値として所有するため。includeの検索基点は`-Iinclude`に揃え、`#include "http/HttpRequest.hpp"`のように機能名を含める。[共有型とシグネチャ](../reports/03_config_cgi_upload.md#cgi-api) · [HTTPの責務と保持](../Requirements.md#http-api) · [Configの型と寿命](../reports/05_config_agreement.md#config-api)

### 実装ファイルを分ける単位

- `HttpRequest`と`HttpResponse`は、状態と処理を追いやすいよう、それぞれ同名の`.hpp`と`.cpp`にまとめる。Configの4クラスも、見たいクラス名から実装が引けるよう同名ファイルに揃える。 [HttpRequestのファイル分割](../Requirements.md#http-request-private-api) · [HttpResponseのファイル分割](../Requirements.md#http-response-private-api) · [Configのファイル分割案](../reports/05_config_agreement.md#config-parser-helpers)
- `Router.cpp`には処理を選ぶ順序、静的パス解決、GET・POST・DELETEの入口を置く。multipart解析、CGI実行指示の生成、CGI出力の検証は、対応する機能を追加する時点で別の`.cpp`に置く。各ファイルで同じ`Router`のメンバー関数を定義するので、呼び出し側の公開APIは1か所で確認できる。
- `Makefile`では`src/`配下の製品用`.cpp`をビルド対象とし、生成した`.o`と依存ファイルは`build/`に機能別の相対パスを保って置く。ヘッダーを変更したときは依存するファイルを再コンパイルし、差分がない2回目の`make`では再リンクしない。テスト用バイナリと試験で生成したデータは製品のビルド・提出物と分ける。

最初の結合前に、tasugiyaと共有型のヘッダー名、includeの書き方、`Makefile`の配置を揃える。ここで提案するのは配置と実装ファイルの単位で、共有型のフィールド、シグネチャ、資源の所有者は各設計資料の契約に従う。

<a id="step-request"></a>

## 1. GETの要求行とヘッダーを解析する

TCPの受信単位はHTTPの行や要求の境界と一致しない。最初の目標は、途中まで届いた行を保持し、続きがそろった時点で解析を進められること。

| ファイル | 変更する内容 |
|---|---|
| `include/http/HttpRequest.hpp` | コンストラクター、`appendData(const char*, std::size_t)`、`getState()`、`getErrorCode()`、合意済みのgetterを宣言する。外部へ返す`State`を`INCOMPLETE / COMPLETE / ERROR`とし、要求行・ヘッダー・本文の解析段階はprivateに置く。コンストラクターで受けた本文上限を要求ごとに保持する。 |
| `src/http/HttpRequest.cpp` | まず要求行とヘッダーをCRLF単位で読み、パスとクエリを分離する。パスを一度だけデコード・正規化し、クエリの表記を保持する。ヘッダー名はASCII小文字にそろえ、全行と重複を保存する。続いて受信バージョン別の`Host`・`Expect`、`Content-Length`・`Transfer-Encoding`・`Connection`の検証を足す。本文が必要な要求の完成判定は手順7で実装する。 |
| `tests/unit/http_request_test.cpp` | 受信断片を直接`appendData()`に渡して、呼び出しごとの状態と最終値を検証する。要求行・ヘッダーの上限、`Host`の欠落・重複、異常な長さ指定、未対応メソッド、確定後の再投入も追加する。 |

**最初の完了条件**は、以下の順で渡すと`INCOMPLETE → INCOMPLETE → COMPLETE`となり、完成した要求のメソッドが`GET`、パスが`/`、本文が空になること。`\r\n`は実際のCR・LFの2バイトとして渡す。

```cpp
"GET / HTTP/1.1\r"
"\nHost: localhost\r\n"
"\r\n"
```

このケースが通ったら、HTTP/1.1の`Host`欠落・重複で`getState() == ERROR`かつ`getErrorCode() == 400`になり、HTTP/1.0の`Host`省略は`COMPLETE`になることまで確認する。最初はLinux上で`c++ -std=c++98 -Wall -Wextra -Werror -Iinclude src/http/HttpRequest.cpp tests/unit/http_request_test.cpp -o /tmp/webserv-http-request-test`で単体テストをビルドし、`/tmp/webserv-http-request-test`を実行できる。[要求行](../Requirements.md#http-request-line) · [ヘッダー](../Requirements.md#http-input-headers) · [内部状態](../Requirements.md#http-request-internals)

<a id="step-config"></a>

## 2. 最小構成を読み込み、設定の検証を広げる

起動時に設定を一度読み、tasugiya側の待ち受けとrysato側のRouterが同じ確定値を使えるようにする。先にデータ型と最小構成を通し、その公開APIで待ち受け側の実装を進められるようにする。

| 順番 | ファイル | 変更する内容 |
|---|---|---|
| 2.1 | `include/config/LocationConfig.hpp`、`src/config/LocationConfig.cpp` | 配信・リダイレクトの種別、root/alias、許可メソッド、index、autoindex、upload、CGIの値とconst getterを定義する。 |
| 2.2 | `include/config/ServerConfig.hpp`、`src/config/ServerConfig.cpp` | 待ち受け先、本文上限、エラーページ、location一覧を保持する。`getHost()`、`getPort()`、`getClientMaxBodySize()`、`getErrorPages()`、`getLocations()`を定義する。 |
| 2.3 | `include/config/Config.hpp`、`src/config/Config.cpp` | server一覧と`getServers()`を定義する。3クラスはC-42の読み取り専用APIに揃え、構築方法は`ConfigParser`をfriendとする暫定案に従う。 |
| 2.4 | `include/config/ConfigParser.hpp`、`src/config/ConfigParser.cpp` | `parse(const std::string&)`を公開し、読み込み → トークン化 → ブロック解析 → 既定値補完・パス解決 → 検証の順で実装する。最初はserver 1個と`location /`で`listen`・`root`・`index`を通す。次に全ディレクティブへ広げ、引数の数や範囲、重複、禁止された併記、listen競合、C-40の起動時検証を実装する。 |
| 2.5 | `conf/default.conf`、`www/site1/index.html`、`tests/unit/config_parser_test.cpp` | 最初の設定と配信先を作る。たとえば`conf/default.conf`から`root ../www/site1;`を指定する。絶対・相対設定パス、相対root、既定値、閉じ括弧やセミコロンの欠落、listen競合、存在しないrootを試す。 |

**最初の共有条件**は、最小設定から待ち受け先・本文上限・配信先をgetterで取得できること。listen省略時は`0.0.0.0:8000`、本文上限省略時は1 MiBになる。設定パスの相対指定は、検証済みの`PWD`を使う仮決定に従ってLinuxで試す。絶対パス指定が`PWD`に依存しないことも確認する。

最初の疎通確認には、次の設定を`conf/default.conf`に置き、`www/site1/index.html`に短いHTMLを用意する。

```nginx
server {
    listen 127.0.0.1:8080;
    location / {
        root ../www/site1;
        index index.html;
    }
}
```

この設定を解析したら、`getServers().size()`が1、最初のserverの`getHost()`が`127.0.0.1`、`getPort()`が`8080`、`getClientMaxBodySize()`が`1048576`になることを確認する。最初のlocationの`getBasePath()`は、設定ファイルの位置を基準にした絶対パスで`www/site1`を指すことを確認する。

**設定全体の完了条件**は、C-01〜42に沿う設定だけを値で返し、不正な設定は`std::runtime_error`で理由を伝えること。`src/main.cpp`との共同結合では、mainが解析結果を`const Config`として保持し、解析失敗時は理由を表示してlisten前に終了する。Configは参照元のEventLoopやClientより長く生存させる。[設定の正本](../reports/05_config_agreement.md#config-decisions) · [公開APIと寿命](../reports/05_config_agreement.md#config-api) · [相対設定パスの仮決定](../reports/05_config_agreement.md#config-pwd-resolution)

<a id="step-response"></a>

## 3. HTTP応答をヘッダーと本文に分けて組み立てる

Clientがヘッダー部と本文を順に部分送信できるよう、送信前の表現を作る。この段階は、文字列の比較で検証できる。

| ファイル | 変更する内容 |
|---|---|
| `include/http/HttpResponse.hpp` | ステータス・ヘッダー・本文を設定するAPIと、`serializeHeaders()`、`getBody() const`を宣言する。本文を移す`setBodyBySwap()`と保持内容を解放する`reset()`も合意済みの宣言に揃える。 |
| `src/http/HttpResponse.cpp` | ステータス行と説明文、CRLFによるヘッダー区切り、終端の空行、`Connection: close`を生成する。確定した本文から`Content-Length`を計算し、本文送信の可否を応答側で判断する。`makeError(code)`はコードと説明文を持つ元応答を作り、エラー本文は手順5で確定する。 |
| `tests/unit/http_response_test.cpp` | 本文付き200と空の200、空本文の301/302、DELETE成功の204を比較する。CGI結合時には205と304の規則も確認する。 |

**完了条件**は、たとえば本文が3バイトの200で`Content-Length: 3`が出力され、ヘッダーが空行で終わり、`getBody()`から元の3バイトを取得できること。204では本文と`Content-Length`を省く。Webserv自身の`Date`生成の省略は暫定案として扱う。[応答生成](../Requirements.md#http-response) · [送信の分離](../Requirements.md#split-response-send) · [送信用API](../Requirements.md#response-send-accessors)

<a id="step-router"></a>

## 4. Routerから、小さな静的ファイルを1件返す

要求解析、設定、ルーティング、応答、ネットワークを一度つなぐ。最初の対象は`GET /index.html`のような通常ファイル。ディレクトリGETは手順6で広げる。

| 順番 | ファイル | 変更する内容 |
|---|---|---|
| 4.1 | `include/net/ConnectionInfo.hpp`、`include/tasks/FileTaskRequests.hpp`、`include/http/Router.hpp` | 接続情報とファイルタスクの指示型を用意する。`Router.hpp`には`RouteResult`と`route()`を宣言し、参照引数の型は前方宣言する。静的GETの呼び出し時にも共有シグネチャで必要な`CgiRequest`の定義は`include/cgi/CgiTypes.hpp`に置く。結果の列挙値に対応する出力引数だけを使う。 |
| 4.2 | `src/http/Router.cpp` | 最長前方一致でlocationを選ぶ → メソッドを確認する → 設定の`return`を扱う → ハンドラーへ渡す、の順に実装する。静的GETではroot/aliasから対象パスを解決し、ファイル種別・読み取り可否を確認して、絶対パスとMIMEを`FileReadRequest`に入れ、`FILE_READ_REQUIRED`を返す。 |
| 4.3 | `tests/unit/router_test.cpp`、`conf/default.conf`、`www/site1/index.html` | ConfigParserで読んだ設定と固定の`ConnectionInfo`を使い、返却値・パス・MIMEを確認する。locationなし、ファイル不在、禁止メソッド、既知・未知の拡張子、空ファイルのケースを追加する。 |
| 4.4 | `include/tasks/FileReadTask.hpp`、`src/tasks/FileReadTask.cpp`、`src/net/Client.cpp`、`src/net/EventLoop.cpp` | tasugiya側との結合で、Clientのタスクが指示を受けて`start → step → takeBody`を実行し、読み取り成功後に200を準備する。accept直後の`getsockname`に成功した接続の情報をRouterへ渡す。取得に失敗した新規fdはClient作成・poll登録の前に一度閉じる。 |
| 4.5 | `Makefile`、`src/main.cpp` | 共同で起動経路をつなぐ。合意した共通ファイルに合わせてコンパイル対象を登録し、`webserv`、`all`、`clean`、`fclean`、`re`を用意する。 |

**完了条件**は、`./webserv conf/default.conf`を起動し、設定のポートへ`curl -i http://127.0.0.1:8080/index.html`を送ると、200とファイルの全バイトを受け取れること。ポートは設定に合わせる。読み取りは各周最大1回・8 KiBの採用案で進める。結合直後に、大きなファイルの配信中にも別接続の小さなGETが処理されるか測る。[Routerの処理順](../Requirements.md#router-internals) · [共有API](../reports/03_config_cgi_upload.md#cgi-api) · [接続先情報](../Requirements.md#getsockname-failure) · [評価項目](../eval.txt)

このGETをデバッガーやテストで追うときは、次の4か所で値を見る。

1. `HttpRequest`が`COMPLETE`になり、`getPath()`が`/index.html`を返す。
2. `Router::route()`が`FILE_READ_REQUIRED`を返す。`file.path`は`www/site1/index.html`を指す絶対パスで、`file.contentType`は`text/html`になる。
3. `FileReadTask`が読み取りを完了し、`takeBody()`がファイルの全バイトをClientへ渡す。
4. Clientが200の応答を用意する。送信時はヘッダーの空行まで送り切ってから本文へ進む。

<a id="step-error-page"></a>

## 5. 内蔵HTMLとカスタムエラーページをつなぐ

要求解析の失敗、Routerで見つけた404、のちにCGIが返す404を、同じ手順で送信できるようにする。Clientは読み取りが終わるまで元の応答を保持する。

| ファイル | 変更する内容 |
|---|---|
| `include/http/HttpResponse.hpp`、`src/http/HttpResponse.cpp` | `prepareErrorPage()`で設定を選ぶ。指定なしなら内蔵HTMLで確定し、指定ありなら`FileReadRequest`を作る。`finishErrorPage(bool, const std::string&)`で読み取り結果を受け、元のコード・説明文・`Allow`等を保持しながら本文関連ヘッダーを更新する。 |
| `src/net/Client.cpp` | 共同結合で`pendingResponse_`に元応答を保持する。必要な場合に`FileReadTask`を開始し、成功・開始失敗・進行中の失敗・期限超過に応じて`finishErrorPage()`へ渡す。本文確定後に送信を準備する。 |
| `conf/default.conf`、`www/errors/404.html`、`tests/unit/http_response_test.cpp` | 404ページを配置し、指定なし、指定ファイルの読み取り成功、空ファイルの成功、読み取り失敗を検証する。405で`Allow`が保持されることも確認する。 |

**完了条件**は、存在しないURLへの404で指定したHTMLが返り、設定したファイルが読めない場合にも404のまま内蔵HTMLが返ること。空ファイルの成功時は空本文として扱い、いずれも最終本文から長さを計算する。[準備と本文確定のAPI](../Requirements.md#error-page-prepare) · [error_pageの期限](../Requirements.md#error-page-timeout-budget)

<a id="step-directory-delete"></a>

## 6. ディレクトリの表示とDELETEを足す

同じ設定・パス解決を使い、GETとDELETEで行う処理をそれぞれ確認する。

| 順番 | ファイル | 変更する内容 |
|---|---|---|
| 6.1 | `src/http/Router.cpp`、`tests/unit/router_test.cpp` | ディレクトリGETを末尾スラッシュ補完 → index → index不在時のautoindexの順で実装する。補完URLは有効な`Host`を使い、HTTP/1.0で`Host`がないときは`ConnectionInfo`を使う。一覧生成を選んだら`AutoindexRequest`へ対象パスとURLパスを入れて返す。 |
| 6.2 | `include/tasks/AutoindexTask.hpp`、`src/tasks/AutoindexTask.cpp`、`src/net/Client.cpp` | 共同結合でClientがタスクを所有し、列挙・ソート・HTML生成を複数周に分ける。完成HTMLを`HttpResponse::setBodyBySwap()`で移し、`prepareResponseBySwap()`で応答全体をClientに引き渡して送信を準備する。 |
| 6.3 | `src/http/Router.cpp`、`tests/unit/router_test.cpp` | 許可されたDELETEを通常ファイルだけに適用する。合意した結果分類に従い、`std::remove`成功時に204を返す。試験の対象は毎回用意した一時ファイルにする。 |
| 6.4 | `conf/default.conf`、`www/site1/`配下の検証用ファイル | indexあり、indexなし・一覧on、indexなし・一覧off、DELETE許可・禁止の経路を用意する。 |

**完了条件**は、ディレクトリの末尾スラッシュが補完され、indexが一覧より優先されること。一覧がONの経路では、名前・リンクのエスケープと並び順を確認する。DELETEは許可された通常ファイルだけが消えて204になり、禁止時の405では`Allow`が付き、対象が残る。空ディレクトリも削除対象から外れる。[静的GET](../Requirements.md#http-static-files) · [autoindex](../Requirements.md#http-autoindex) · [DELETE](../Requirements.md#http-delete)

例えば、`location /`の`root`配下に`listing`ディレクトリを作る。`GET /listing`で`Location: http://127.0.0.1:8080/listing/`と301を確認する。`GET /listing/`では、ディレクトリ内に`index.html`があればその内容を返し、indexがなく一覧がONなら名前とリンクを返す。削除試験では、DELETEを許可したlocationの配信先に`delete-me.txt`を置き、対応するURLへ`DELETE`を送る。204を受け取った後にファイルが消えたことをファイルシステムで確認する。

<a id="step-request-body"></a>

## 7. POSTに先立って、固定長とchunkedの本文受信を完成させる

途中まで届いた要求を保存やCGI処理へ渡すと、部分本文で副作用が起きる。GET・POST・DELETEに共通する本文の完成条件を`HttpRequest`で実装する。

| 順番 | ファイル | 変更する内容 |
|---|---|---|
| 7.1 | `include/http/HttpRequest.hpp`、`src/http/HttpRequest.cpp` | `Content-Length`の残りバイト数を追跡する。指定長に達したら完成とし、宣言時点で上限超過が分かれば413にする。NULを含む本文をバイト列として保持する。 |
| 7.2 | 同上 | chunkedのサイズ行 → 本文 → CRLFを反復し、ゼロサイズ・trailer・終端空行まで処理する。extensionとtrailerは構文を確認して捨てる。復号後の本文上限と付加情報の上限はそれぞれの規則で検査する。完成後の`releaseBody()`も実装する。 |
| 7.3 | `tests/unit/http_request_test.cpp`、`src/net/Client.cpp` | 固定長・chunkedを断片で入力し、正常系、本文長ぴったり・1バイト超過、サイズ行やCRLF途中の分割、不正なサイズ・区切り・trailerを確認する。共同結合で未完了のEOFや期限超過をClientが処理し、Routerは完成した要求だけを受け取る。 |

**完了条件**は、断片をどこで区切っても復号結果が一致し、固定長は必要な本文バイトがそろった時点、chunkedは最後の空行まで受け取った時点で完成すること。次のチャンクの宣言から本文上限超過が判明したら、その本文が届く前に413を確定する。[本文とchunked](../Requirements.md#http-request-body) · [本文解放API](../Requirements.md#request-release-body-api)

本文上限を3バイトにした単体試験では、`Content-Length: 3`の要求に`ab`を渡した時点では`INCOMPLETE`、続けて`c`を渡すと`COMPLETE`で本文は`abc`になる。chunkedでは、ヘッダー完了後に`"3\r\nab"`、`"c\r\n0\r\n"`、`"\r\n"`の順で渡し、最後の入力で同じ`abc`が得られることを確認する。同じ上限で最初のチャンクのサイズ行が`"4\r\n"`なら、その入力だけで413になる。

<a id="step-upload"></a>

## 8. multipartを検証して保存を依頼する

Routerがアップロード内容を確定し、実際の保存と途中ファイルの回収はClient側のタスクが担当する。

| ファイル | 変更する内容 |
|---|---|
| `src/http/Router.cpp`、`src/http/RouterUpload.cpp`、`tests/unit/router_upload_test.cpp` | `Router.cpp`の`handlePost()`からアップロード処理へ進む。`RouterUpload.cpp`にmultipartの境界、単一ファイル、保存名、ファイルのバイト列を検証する実装を置く。成功時は保存先の絶対パス・保存名・本文を`FileWriteRequest`へ入れ、`FILE_WRITE_REQUIRED`を返す。 |
| `include/http/HttpResponse.hpp`、`src/http/HttpResponse.cpp`、`tests/unit/http_response_test.cpp` | `makeUploadSuccess(filename)`で、保存名をHTMLエスケープした200の結果ページを作る。 |
| `include/tasks/FileWriteTask.hpp`、`src/tasks/FileWriteTask.cpp`、`src/net/Client.cpp` | 共同結合で新規作成、分割書き込み、close、失敗時の途中ファイル回収を行う。本文はswapでタスクへ移し、契約に従って元の要求本文を解放する。全量保存とcloseの成功後、`takeFilename()`で受け取った保存名から結果ページを生成する。 |
| `conf/default.conf`、`var/uploads/` | 保存先のディレクトリを起動前に用意し、`conf/default.conf`の該当locationで`upload_store ../var/uploads;`とPOST許可を設定する。保存したファイルをGETで確認する場合は、そのディレクトリを公開するrouteを明示的に設定する。 |

**完了条件**は、`curl -F 'file=@sample.txt' http://127.0.0.1:8080/files/`相当の操作で元と同じバイトが保存され、200が返ること。URLは設定に合わせる。同名時は409で既存ファイルを保ち、途中失敗・期限超過で成功応答が作られず、途中ファイルが回収されることを確認する。大きなアップロード中も別接続の小さなGETが進むか測る。[アップロードの仕様](../Requirements.md#http-upload) · [保存タスク](../Requirements.md#file-write-design) · [保存成功応答](../Requirements.md#upload-success-api)

<a id="step-cgi"></a>

## 9. CGIへの入力とCGIからの出力を先に単体で確認する

rysatoはCGI実行に必要な値を作り、返ってきたstdoutを検証して応答にする。tasugiya側のプロセス制御とつなぐ前に、用意した`ConnectionInfo`とstdout文字列でHTTP側の判断を確認できる。

| 順番 | ファイル | 変更する内容 |
|---|---|---|
| 9.1 | `include/http/Router.hpp`、`src/http/Router.cpp`、`src/http/RouterCgiRequest.cpp` | GET/POSTからどの条件でCGIへ進むかは`Router.cpp`に置く。CGI対象の解決と要求生成は`RouterCgiRequest.cpp`に置き、`findCgiScript()`でスクリプトと`PATH_INFO`を解決し、`prepareCgiRequest()`でインタープリター、スクリプト、cwd、環境変数、復号済み本文を組み立てる。GET/POSTそれぞれのindex探索を実装し、POSTのディレクトリ処理、非CGI対象の405、index不在時の403を合意どおり扱う。 |
| 9.2 | `include/http/Router.hpp`、`src/http/RouterCgiOutput.cpp`、必要に応じて`src/http/HttpResponse.cpp` | `Router::parseCgiOutput()`でstdoutのヘッダーと本文を検証する。Status・Location・Content-Type・長さ・転送ヘッダーと本文を送れないコードを扱う。不正出力は502、検証済み応答は通常のエラーページ準備経路へ渡す。 |
| 9.3 | `tests/unit/router_cgi_test.cpp`、`conf/default.conf`、`www/cgi/echo.py` | 環境変数の名前・値・省略、本文と長さ、stdoutの正常系と異常系を確認する。動作確認用PythonではGETのクエリ、POSTの標準入力、相対パスでのファイル参照を検証する。 |
| 9.4 | `src/cgi/CgiExecutor.cpp`、`src/cgi/CgiProcess.cpp`、`src/net/EventLoop.cpp`、`src/net/Client.cpp` | tasugiya側との結合で`CGI_REQUIRED`から起動し、単一のpollでパイプを進める。正常終了とstdoutのEOFを確認して`CgiResult`を引き渡し、起動・実行失敗は合意したステータスと回収処理へ渡す。 |

**完了条件**は、GETとPOSTの両方で実行でき、chunked POSTは復号済み本文でCGIに届くこと。スクリプトが相対パスでファイルを読めること、異常終了・不正出力・期限超過の各経路が既定の応答になり、別の接続を処理できることも確認する。[CGIの決定事項](../Requirements.md#cgi-decisions) · [対象解決](../Requirements.md#router-target-api) · [担当と共有API](../reports/03_config_cgi_upload.md#cgi-api)

`GET /cgi/echo.py/extra?name=taro`を使う場合は、スクリプトに`SCRIPT_NAME=/cgi/echo.py`、`PATH_INFO=/extra`、`QUERY_STRING=name=taro`が届くことを確認する。出力解析の単体試験では`"Content-Type: text/plain\r\n\r\nhello"`から200と本文`hello`が得られ、通常の文書応答で`Content-Type`を欠いた出力は502になることを確認する。

<a id="step-review"></a>

## 10. Linuxで評価手順を通し、提出物をそろえる

| ファイル | 変更する内容と完了条件 |
|---|---|
| `Makefile` | C++98と必須警告フラグでビルドし、ソースを変更せず2回目の`make`を実行すると不要な再リンクが発生しない。 |
| `include/log/Logger.hpp`、`src/log/Logger.cpp` | ログを`[LEVEL] message`形式で出力し、レベルで絞り込めるようにする。結合試験でファイル処理や資源回収に失敗したときに、対応する診断を確認できるようにする。 |
| `conf/default.conf`、追加のデモ設定、`www/`配下 | 複数ポートの別サイト、設定競合、本文上限、root/alias、index、リダイレクト、autoindex、カスタム404、許可メソッド、アップロードと取得、CGI GET/POSTを再現できる設定とファイルを用意する。 |
| `tests/unit/`、`tests/integration/` | 単体テストは`unit/`へ、起動済みサーバーを検証する手順やスクリプトは`integration/`へ置く。Linuxで部分送受信、EOF・切断、期限、エラー後のfd・メモリ回収を試す。通常ファイルの配信・保存中の小さなGETやCGIの進行を測る。空ページのGETを`siege -b`で繰り返し、Availabilityが99.5%を超え、接続がハングせず、メモリが増え続けないことを確かめる。実測条件と結果を残す。 |
| `README.md` | 提出用の英語READMEに、指定の先頭行、Description、Instructions、Resources、AIを利用した作業と箇所を書く。使用例は実際に動く設定とコマンドに揃える。 |

分割したファイルI/Oでも、個々の同期呼び出しにはディスク待ちが発生し得る。並行試験では、小さなGET単独時と大きな配信・保存を重ねた時の応答時間を記録し、CGIと期限確認も進むかを確かめる。評価条件に届かない場合は、測定結果をもとに処理量、メモリ保持、I/Oや計時の方式を見直す。[試験項目と進行計画](../reports/04_testing_and_workplan.md) · [設計の受入条件](../Requirements.md#http-network-boundary) · [提出用READMEの要件](../Requirements.md#submission-readme)
