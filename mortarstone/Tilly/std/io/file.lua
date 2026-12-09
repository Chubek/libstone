return {forms = {ReadText=true}, options={ReadText={encoding="string"}}, read = function(path, encoding)
  assert(encoding == nil or encoding == "UTF-8", "unsupported file encoding")
  return file_read(path)
end}
