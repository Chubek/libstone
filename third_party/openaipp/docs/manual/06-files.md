# Chapter 6: Files and Uploads

The Files API manages file uploads for fine-tuning, assistants, and other
file-based operations.

## Low-Level API

```cpp
namespace low = openapipp::low;

low::HttpClient http(low::from_env());

// List all files
std::string files = low::files_list(http);

// Delete a file
std::string result = low::files_delete(http, "file-abc123");
```

## File Purpose

When uploading a file, specify its purpose:

- `"fine-tune"`: For fine-tuning training data
- `"assistants"`: For use with the Assistants API
- `"batch"`: For batch API input files
- `"vision"`: For vision-related files

## File Operations

The low-level API supports:

- `files_list`: List all uploaded files
- `files_delete`: Delete a file by ID

`low::files_upload` accepts multipart form data and `low::files_content`
returns bytes in a `std::string`, including any embedded NULs. The typed
client offers `client.files().upload(upload)` with a `high::FileUpload`, and
`client.files().content(id)` to download the bytes.

## Multipart Uploads

Include `<OpenAIpp/High/Uploads.hpp>` to use `high::UploadsApi` with the
HTTP client you already have. Set the total byte count and MIME type when
creating the upload, then add each chunk as a part. The order of IDs passed
to `complete` determines the order of bytes in the file.

```cpp
#include <OpenAIpp/High/Client.hpp>
#include <OpenAIpp/High/Uploads.hpp>

namespace high = openapipp::high;

high::Upload upload_training_data(high::Client& client,
                                  std::int64_t total_bytes,
                                  const std::vector<std::string>& chunks)
{
    high::UploadsApi uploads(client.low());
    high::UploadCreateRequest request{
        "training.jsonl", "application/jsonl", total_bytes,
        high::FilePurpose::fine_tune, high::FileExpirationAfter{3600}
    };
    const auto upload = uploads.create(request);

    high::UploadCompleteRequest completion;
    for (const auto& chunk : chunks)
        completion.part_ids.push_back(
            uploads.add_part(upload.id.value(), chunk).id);

    return uploads.complete(upload.id.value(), completion);
}
```

The caller supplies the chunks. Each part can be up to 64 MB and the
upload can total up to 8 GB. The completed parts must add up to the byte
count declared at creation. `UploadCompleteRequest::md5` can hold an
optional checksum of the whole file. To abandon a pending upload, call
`uploads.cancel(upload.id.value())`.

The Uploads API accepts `assistants`, `batch`, `fine_tune`, and `vision`
purposes. The optional file expiry is relative to the file's creation
time and must be between 3,600 and 2,592,000 seconds.
`Upload::expires_at` is the upload session's expiry. The completed
upload's `file` contains its own optional `expires_at`. If the service
returns a null file size, `FileObject::bytes` is zero and
`FileObject::raw` retains `"bytes": null`.

## Next Steps

The next chapter covers the Fine-tuning API for creating custom models.
