# OpenAIpp

OpenAIpp 0.2 is a header-only C++20 client for the OpenAI API. The raw
`openapipp::low` wrappers return response bodies as strings. The
`openapipp::high` layer adds typed requests and responses for common
endpoints. The optional `openapipp::dsl` layer composes request stages; it
uses DSLtk. For incremental Responses and Chat Completions output, use
`openapipp::stream`.

The [vendored-spec notes](openapi-revision.md) explain how to regenerate the
endpoint metadata. The metadata includes operations that do not yet have
wrappers.

## Manual

1. [Introduction to OpenAIpp](manual/01-introduction.md)
2. [Chat Completions](manual/02-chat.md)
3. [Responses API](manual/03-responses.md)
4. [Embeddings](manual/04-embeddings.md)
5. [Models](manual/05-models.md)
6. [Files and Uploads](manual/06-files.md)
7. [Fine-tuning](manual/07-fine-tuning.md)
8. [Legacy Assistants](manual/08-assistants.md)
9. [Audio](manual/09-audio.md)
10. [Images](manual/10-images.md)
11. [Moderations](manual/11-moderations.md)
12. [Advanced Topics](manual/12-advanced.md)

OpenAIpp is released under the MIT license.
