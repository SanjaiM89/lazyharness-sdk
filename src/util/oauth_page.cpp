#include "util/oauth_page.hpp"

#include <algorithm>
#include <optional>
#include <string>

#include "schema/codec.hpp"

namespace lazycode::util::oauth_page {

namespace {

std::string replaceAll(std::string value, const std::string &needle, const std::string &replacement) {
  if (needle.empty()) return value;
  size_t position = 0;
  while ((position = value.find(needle, position)) != std::string::npos) {
    value.replace(position, needle.size(), replacement);
    position += replacement.size();
  }
  return value;
}

std::string trim(std::string value) {
  const char *spaces = " \t\n\r\v\f";
  const size_t start = value.find_first_not_of(spaces);
  if (start == std::string::npos) return "";
  const size_t end = value.find_last_not_of(spaces);
  return value.substr(start, end - start + 1);
}

std::string escapeHtml(std::string value) {
  value = replaceAll(std::move(value), "&", "&amp;");
  value = replaceAll(std::move(value), "<", "&lt;");
  value = replaceAll(std::move(value), ">", "&gt;");
  value = replaceAll(std::move(value), "\"", "&quot;");
  value = replaceAll(std::move(value), "'", "&#39;");
  return value;
}

std::string scriptString(const std::string &value) {
  const std::string json = lazycode::schema::Json(value).dump();
  return replaceAll(json, "<", "\\u003c");
}

const char *AUTO_CLOSE_SCRIPT = R"OCPAGE(setTimeout(function(){try{window.close()}catch(e){}},2500))OCPAGE";
const char *STYLES = R"OCPAGE(
  :root { color-scheme: light dark;
    --oc-bg: #f8f8f8;
    --oc-card: #fcfcfc;
    --oc-text-strong: #171717;
    --oc-text-base: #6f6f6f;
    --oc-text-weak: #8f8f8f;
    --oc-border-weak: #e5e5e5;
    --oc-icon-strong: #171717;
    --oc-icon-base: #8f8f8f;
    --oc-icon-weak: #dbdbdb;
    --oc-success: #2dba26;
    --oc-error: #ed4831;
    --oc-detail-bg: #fff8f6;
    --oc-detail-border: #fdc3b7;
    --oc-shadow: 0 16px 48px -6px rgba(0,0,0,.10), 0 6px 12px -2px rgba(0,0,0,.05), 0 1px 2px rgba(0,0,0,.06);
    --oc-font-sans: ui-sans-serif, system-ui, -apple-system, BlinkMacSystemFont, "Segoe UI", sans-serif;
    --oc-font-mono: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, "Liberation Mono", "Courier New", monospace;
  }
  @media (prefers-color-scheme: dark) { :root:not([data-theme="light"]) {
    --oc-bg: #101010;
    --oc-card: #161616;
    --oc-text-strong: rgba(255,255,255,.936);
    --oc-text-base: rgba(255,255,255,.618);
    --oc-text-weak: rgba(255,255,255,.422);
    --oc-border-weak: #282828;
    --oc-icon-strong: #ededed;
    --oc-icon-base: #7e7e7e;
    --oc-icon-weak: #343434;
    --oc-success: #12c905;
    --oc-error: #fc533a;
    --oc-detail-bg: #28110c;
    --oc-detail-border: #6a1206;
    --oc-shadow: 0 16px 48px -6px rgba(0,0,0,.55), 0 6px 12px -2px rgba(0,0,0,.35), 0 1px 2px rgba(0,0,0,.4); } }
  :root[data-theme="dark"] {
    --oc-bg: #101010;
    --oc-card: #161616;
    --oc-text-strong: rgba(255,255,255,.936);
    --oc-text-base: rgba(255,255,255,.618);
    --oc-text-weak: rgba(255,255,255,.422);
    --oc-border-weak: #282828;
    --oc-icon-strong: #ededed;
    --oc-icon-base: #7e7e7e;
    --oc-icon-weak: #343434;
    --oc-success: #12c905;
    --oc-error: #fc533a;
    --oc-detail-bg: #28110c;
    --oc-detail-border: #6a1206;
    --oc-shadow: 0 16px 48px -6px rgba(0,0,0,.55), 0 6px 12px -2px rgba(0,0,0,.35), 0 1px 2px rgba(0,0,0,.4); }
  :root[data-theme="light"] {
    --oc-bg: #f8f8f8;
    --oc-card: #fcfcfc;
    --oc-text-strong: #171717;
    --oc-text-base: #6f6f6f;
    --oc-text-weak: #8f8f8f;
    --oc-border-weak: #e5e5e5;
    --oc-icon-strong: #171717;
    --oc-icon-base: #8f8f8f;
    --oc-icon-weak: #dbdbdb;
    --oc-success: #2dba26;
    --oc-error: #ed4831;
    --oc-detail-bg: #fff8f6;
    --oc-detail-border: #fdc3b7;
    --oc-shadow: 0 16px 48px -6px rgba(0,0,0,.10), 0 6px 12px -2px rgba(0,0,0,.05), 0 1px 2px rgba(0,0,0,.06); }

  * { box-sizing: border-box; }
  html, body { margin: 0; height: 100%; }
  body {
    min-height: 100vh;
    display: grid;
    place-items: center;
    padding: 24px;
    background: var(--oc-bg);
    color: var(--oc-text-base);
    font-family: var(--oc-font-sans);
    line-height: 1.5;
    -webkit-font-smoothing: antialiased;
    text-rendering: optimizeLegibility;
  }
  .card {
    width: min(100%, 28rem);
    padding: 2.25rem 2rem 1.75rem;
    background: var(--oc-card);
    border: 1px solid var(--oc-border-weak);
    border-radius: 14px;
    box-shadow: var(--oc-shadow);
    text-align: center;
  }
  .brand { display: flex; justify-content: center; margin-bottom: 1.75rem; }
  .brand svg { height: 19px; width: auto; }
  .status { display: flex; justify-content: center; margin-bottom: 1.125rem; }
  .icon { display: none; line-height: 0; }
  .icon svg { display: block; }
  .card[data-status="pending"] .icon-pending,
  .card[data-status="success"] .icon-success,
  .card[data-status="error"] .icon-error,
  .card[data-status="cancelled"] .icon-cancelled { display: block; }
  .icon-success { color: var(--oc-success); }
  .icon-error { color: var(--oc-error); }
  .icon-pending { color: var(--oc-text-weak); }
  .icon-cancelled { color: var(--oc-icon-base); }
  .headline { margin: 0; font-size: 1.1875rem; font-weight: 500; line-height: 1.3; letter-spacing: -0.012em; color: var(--oc-text-strong); }
  .message { margin: 0.5rem 0 0; font-size: 0.9375rem; color: var(--oc-text-base); }
  .detail {
    margin: 1.25rem 0 0;
    padding: 0.75rem 0.875rem;
    text-align: left;
    font-family: var(--oc-font-mono);
    font-size: 0.8125rem;
    line-height: 1.55;
    color: var(--oc-text-strong);
    background: var(--oc-detail-bg);
    border: 1px solid var(--oc-detail-border);
    border-radius: 8px;
    white-space: pre-wrap;
    word-break: break-word;
    max-height: 9.5rem;
    overflow: auto;
  }
  .detail[hidden] { display: none; }
  .footnote { margin: 1.5rem 0 0; font-size: 0.8125rem; color: var(--oc-text-weak); }
  .spinner { animation: oc-spin 0.8s linear infinite; transform-origin: center; }
  @keyframes oc-spin { to { transform: rotate(360deg); } }
)OCPAGE";
const char *WORDMARK = R"OCPAGE(<svg class="wordmark" xmlns="http://www.w3.org/2000/svg" viewBox="0 0 234 42" fill="none" aria-label="OpenCode" role="img">
        <path d="M18 30H6V18H18V30Z" fill="var(--oc-icon-weak)" />
        <path d="M18 12H6V30H18V12ZM24 36H0V6H24V36Z" fill="var(--oc-icon-base)" />
        <path d="M48 30H36V18H48V30Z" fill="var(--oc-icon-weak)" />
        <path d="M36 30H48V12H36V30ZM54 36H36V42H30V6H54V36Z" fill="var(--oc-icon-base)" />
        <path d="M84 24V30H66V24H84Z" fill="var(--oc-icon-weak)" />
        <path d="M84 24H66V30H84V36H60V6H84V24ZM66 18H78V12H66V18Z" fill="var(--oc-icon-base)" />
        <path d="M108 36H96V18H108V36Z" fill="var(--oc-icon-weak)" />
        <path d="M108 12H96V36H90V6H108V12ZM114 36H108V12H114V36Z" fill="var(--oc-icon-base)" />
        <path d="M144 30H126V18H144V30Z" fill="var(--oc-icon-weak)" />
        <path d="M144 12H126V30H144V36H120V6H144V12Z" fill="var(--oc-icon-strong)" />
        <path d="M168 30H156V18H168V30Z" fill="var(--oc-icon-weak)" />
        <path d="M168 12H156V30H168V12ZM174 36H150V6H174V36Z" fill="var(--oc-icon-strong)" />
        <path d="M198 30H186V18H198V30Z" fill="var(--oc-icon-weak)" />
        <path d="M198 12H186V30H198V12ZM204 36H180V6H198V0H204V36Z" fill="var(--oc-icon-strong)" />
        <path d="M234 24V30H216V24H234Z" fill="var(--oc-icon-weak)" />
        <path d="M216 12V18H228V12H216ZM234 24H216V30H234V36H210V6H234V24Z" fill="var(--oc-icon-strong)" />
      </svg>)OCPAGE";
const char *ICON_CHECK = R"OCPAGE(<svg viewBox="0 0 24 24" width="30" height="30" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="9" /><path d="m8.5 12.5 2.4 2.4 4.6-5.4" /></svg>)OCPAGE";
const char *ICON_CROSS = R"OCPAGE(<svg viewBox="0 0 24 24" width="30" height="30" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="9" /><path d="m9 9 6 6m0-6-6 6" /></svg>)OCPAGE";
const char *ICON_DASH = R"OCPAGE(<svg viewBox="0 0 24 24" width="30" height="30" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><circle cx="12" cy="12" r="9" /><path d="M8.5 12h7" /></svg>)OCPAGE";
const char *ICON_SPINNER = R"OCPAGE(<svg class="spinner" viewBox="0 0 24 24" width="30" height="30" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><circle cx="12" cy="12" r="9" opacity="0.2" /><path d="M21 12a9 9 0 0 0-9-9" /></svg>)OCPAGE";

std::string bootstrapScript(const BootstrapOptions &options) {
  return std::string(R"OCPAGE(var PROVIDER=)OCPAGE") + scriptString(options.provider.value_or("")) + R"OCPAGE(;
var TOKEN_URL=new URL()OCPAGE" + scriptString(options.tokenPath) + R"OCPAGE(,window.location.origin).href;
(function(){
  var card=document.getElementById("oc-card"),headline=document.getElementById("oc-headline"),message=document.getElementById("oc-message"),detail=document.getElementById("oc-detail"),footnote=document.getElementById("oc-footnote");
  function fail(text){card.dataset.status="error";headline.textContent="Authorization failed";message.textContent=PROVIDER?("OpenCode couldn't finish connecting to "+PROVIDER+"."):"OpenCode couldn't complete authorization.";if(text){detail.textContent=text;detail.hidden=false}footnote.textContent="Close this window and try again from OpenCode."}
  function ok(){card.dataset.status="success";headline.textContent="Authorization successful";message.textContent=PROVIDER?("OpenCode is now connected to "+PROVIDER+"."):"OpenCode is now authorized.";detail.hidden=true;footnote.textContent="You can close this window.";setTimeout(function(){try{window.close()}catch(e){}},2500)}
  try{
    var hash=new URLSearchParams((window.location.hash||"").slice(1));
    var search=new URLSearchParams(window.location.search||"");
    var err=hash.get("error")||search.get("error");
    var errDescription=hash.get("error_description")||search.get("error_description");
    var body=err?{error:err,error_description:errDescription||""}:{access_token:hash.get("access_token")||"",expires_in:hash.get("expires_in")||"0",state:hash.get("state")||""};
    fetch(TOKEN_URL,{method:"POST",headers:{"Content-Type":"application/json"},body:JSON.stringify(body)}).then(function(res){
      if(!res.ok)return res.text().catch(function(){return""}).then(function(t){throw new Error(t||("callback failed ("+res.status+")"))});
      if(err){fail(errDescription||err);return}
      ok();
    }).catch(function(e){fail(String(e&&e.message?e.message:e))});
  }catch(e){fail(String(e&&e.message?e.message:e))}
})())OCPAGE";
}

std::string renderCard(const std::string &status, const std::string &headline, const std::string &message,
                       const std::optional<std::string> &rawDetail, const std::string &footnote) {
  const std::string detail = rawDetail ? trim(*rawDetail) : "";
  std::string out = "<main class=\"card\" id=\"oc-card\" data-status=\"" + status +
                    "\" role=\"status\" aria-live=\"polite\">\n"
                    "      <div class=\"brand\">" + std::string(WORDMARK) + "</div>\n"
                    "      <div class=\"status\" aria-hidden=\"true\">\n"
                    "        <span class=\"icon icon-pending\">" + std::string(ICON_SPINNER) + "</span>\n"
                    "        <span class=\"icon icon-success\">" + std::string(ICON_CHECK) + "</span>\n"
                    "        <span class=\"icon icon-error\">" + std::string(ICON_CROSS) + "</span>\n"
                    "        <span class=\"icon icon-cancelled\">" + std::string(ICON_DASH) + "</span>\n"
                    "      </div>\n"
                    "      <h1 class=\"headline\" id=\"oc-headline\">" + escapeHtml(headline) + "</h1>\n"
                    "      <p class=\"message\" id=\"oc-message\">" + message + "</p>\n"
                    "      <pre class=\"detail\" id=\"oc-detail\"" + (detail.empty() ? " hidden" : "") + ">" +
                    (detail.empty() ? "" : escapeHtml(detail)) + "</pre>\n"
                    "      <p class=\"footnote\" id=\"oc-footnote\">" + escapeHtml(footnote) + "</p>\n"
                    "    </main>";
  return out;
}

std::string renderDocument(const std::string &title, const std::string &body, const std::optional<std::string> &script) {
  std::string out = "<!doctype html>\n"
                    "<html lang=\"en\">\n"
                    "  <head>\n"
                    "    <meta charset=\"utf-8\" />\n"
                    "    <meta name=\"viewport\" content=\"width=device-width, initial-scale=1\" />\n"
                    "    <meta name=\"robots\" content=\"noindex\" />\n"
                    "    <title>" + escapeHtml(title) + " \xC2\xB7 OpenCode</title>\n"
                    "    <style>" + std::string(STYLES) + "</style>\n"
                    "  </head>\n"
                    "  <body>\n"
                    "    " + body;
  if (script) out += "\n    <script>" + *script + "</script>";
  out += "\n  </body>\n</html>";
  return out;
}

}  // namespace

std::string success(const CallbackPageOptions &options) {
  const std::string message = options.provider
      ? "OpenCode is now connected to " + escapeHtml(*options.provider) + "."
      : "OpenCode is now authorized.";
  std::optional<std::string> script;
  if (options.autoClose) script = AUTO_CLOSE_SCRIPT;
  return renderDocument("Authorization successful",
      renderCard("success", "Authorization successful", message, std::nullopt, "You can close this window."), script);
}

std::string error(const std::string &detail, const CallbackPageOptions &options) {
  const std::string message = options.provider
      ? "OpenCode couldn't finish connecting to " + escapeHtml(*options.provider) + "."
      : "OpenCode couldn't complete authorization.";
  return renderDocument("Authorization failed",
      renderCard("error", "Authorization failed", message, detail,
                 "Close this window and try again from OpenCode."), std::nullopt);
}

std::string cancelled(const CallbackPageOptions &options) {
  const std::string message = options.provider
      ? "You didn't connect OpenCode to " + escapeHtml(*options.provider) + "."
      : "OpenCode wasn't connected.";
  return renderDocument("Authorization cancelled",
      renderCard("cancelled", "Authorization cancelled", message, std::nullopt, "You can close this window."),
      std::nullopt);
}

std::string bootstrap(const BootstrapOptions &options) {
  const std::string message = options.provider
      ? "Completing your " + escapeHtml(*options.provider) + " authorization."
      : "Completing authorization.";
  return renderDocument("Finishing sign-in",
      renderCard("pending", "Finishing sign-in", message, std::nullopt,
                 "You can close this window once sign-in finishes."),
      bootstrapScript(options));
}

}  // namespace lazycode::util::oauth_page
