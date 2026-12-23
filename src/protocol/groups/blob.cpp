#include "protocol/groups/blob.hpp"

namespace lazycode::protocol::groups {

namespace {

constexpr std::string_view EXPERIMENTAL = "Experimental: may change without compatibility guarantees.";

std::string described(const std::string &description) { return description + " " + std::string(EXPERIMENTAL); }

}  // namespace

std::vector<Route> blobEndpoints() {
  std::vector<Route> out;
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/blob",
      .operationId = "experimental.blob.list",
      .summary = "List blobs",
      .description = described("List stored blobs newest first, one session's or every blob, or those whose mime "
                               "type starts with a prefix. Use cursor.next or cursor.previous to move through the pages."),
      .tags = {"experimental"},
      .query = {QueryParameter{"sessionID", "Session.ID", std::nullopt, false, "Only blobs made in this session."},
                QueryParameter{"mime", "string", std::nullopt, false,
                               "Only blobs whose mime type starts with this, matched case-sensitively: video/ for "
                               "every video, image/png for PNGs."},
                QueryParameter{"limit", "PositiveInt", std::nullopt, false,
                               "Maximum number of blobs to return. Defaults to 50."},
                QueryParameter{"cursor", "BlobStore.ListCursor", std::nullopt, false,
                               "Opaque cursor from a previous page's cursor.next or cursor.previous. It carries "
                               "that page's filter, so sessionID and mime are ignored."}},
      .success = "Blob.ListResponse",
      .errors = {"InvalidCursorError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/blob",
      .operationId = "experimental.blob.create",
      .summary = "Create blob",
      .description = described("Store the raw request body as a new blob. Its type is read from its first bytes, "
                               "falling back to the request's content-type; an image's or video's size and a video's "
                               "length are read from its headers."),
      .tags = {"experimental"},
      .query = {QueryParameter{"name", "string", std::nullopt, false, "A display name, such as the file name."},
                QueryParameter{"sessionID", "Session.ID", std::nullopt, false,
                               "The session the blob belongs with. A label only: deleting the session keeps the blob."}},
      .requestBody = "Uint8Array",
      .success = "{ data: BlobStore.Info }",
      .errors = {"InvalidRequestError", "ServiceUnavailableError", "SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/blob/:blobID",
      .operationId = "experimental.blob.get",
      .summary = "Get blob",
      .description = described("Read a stored blob's info. Its bytes are at /content."),
      .tags = {"experimental"},
      .params = {{"blobID", "BlobStore.ID"}},
      .success = "{ data: BlobStore.Info }",
      .errors = {"BlobNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/blob/:blobID/content",
      .operationId = "experimental.blob.content",
      .summary = "Read blob content",
      .description = described("Stream a stored blob's bytes, such as a generated video, with single byte Range, "
                               "ETag and 304 Not Modified support."),
      .tags = {"experimental"},
      .params = {{"blobID", "BlobStore.ID"}},
      .success = "Uint8Array",
      .successContentType = "application/octet-stream",
      .errors = {"BlobNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::patch,
      .path = "/api/experimental/blob/:blobID",
      .operationId = "experimental.blob.update",
      .summary = "Update blob",
      .description = described("Change a blob's name or metadata. Its bytes, and what was read from them, never "
                               "change."),
      .tags = {"experimental"},
      .params = {{"blobID", "BlobStore.ID"}},
      .requestBody = "Blob.UpdatePayload",
      .success = "{ data: BlobStore.Info }",
      .errors = {"BlobNotFoundError", "InvalidRequestError"},
  });
  out.push_back(Route{
      .method = Method::delete_,
      .path = "/api/experimental/blob/:blobID",
      .operationId = "experimental.blob.remove",
      .summary = "Delete blob",
      .description = described("Delete a blob and its bytes. Returns 409 if it is still referenced by a session."),
      .tags = {"experimental"},
      .params = {{"blobID", "BlobStore.ID"}},
      .errors = {"BlobNotFoundError", "ConflictError"},
  });
  return out;
}

}  // namespace lazycode::protocol::groups
