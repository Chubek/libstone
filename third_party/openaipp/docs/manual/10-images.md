# Chapter 10: Images

The Images API generates images from text prompts and edits existing images.

## Image Generations

Create images from text descriptions using GPT Image models:

```cpp
namespace low = openapipp::low;

low::HttpClient http(low::from_env());

// Generate an image
std::string result = low::images_generate(http, R"({
  "model": "gpt-image-2.6-flare",
  "prompt": "A serene mountain landscape at sunset",
  "n": 1,
  "size": "1024x1024"
})");
```

GPT Image responses include base64-encoded images in `data[].b64_json`.

## Image Quality and Size

GPT Image models accept quality settings such as `"low"`, `"medium"`, and
`"high"`, and sizes such as `"1024x1024"`, `"1536x1024"`, and `"1024x1536"`.
Available settings vary by model.

## Image Edits

Send a JSON edit with one to 16 image references. Each reference provides
exactly one `image_url` (including a data URL) or `file_id` (for an uploaded
file). The client forwards these values to the API without fetching the images.

```cpp
#include <OpenAIpp/High/Images.hpp>

namespace high = openapipp::high;

high::ImageEditRequest request;
request.prompt = "Give the first image a watercolor palette using the second image as reference.";
request.images = {
  {.image_url = "https://example.com/source-image.png"},
  {.file_id = "file-abc123"},
};
request.extra["output_format"] = "png";
// Omitting the model lets the API choose its default.
auto edited = high::images_edit(http, request);
```

You can optionally attach a `mask` or `markup` reference; these options are
mutually exclusive. The typed helper returns a non-streaming response with
image results in `edited.data`, usage in `edited.usage`, and the full JSON
response in `edited.raw`. Use `low::images_edit_json` to send a raw JSON body.

To send local image bytes directly, use the multipart endpoint helper:

```cpp
// form is an openapipp::http::MultipartForm with image, prompt and optional mask.
auto edited = low::images_edit(http, std::move(form));
```

## Image Variations

The legacy variations endpoint is retired. To create a variation, send an
image edit with a GPT Image model and a prompt describing the desired changes.

## Next Steps

The next chapter covers the Moderations API for content safety classification.
