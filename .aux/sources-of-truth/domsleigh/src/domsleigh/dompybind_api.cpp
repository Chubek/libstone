#include <dompybind/dompybind.hpp>

#include <string>

namespace py = dompybind;

static std::string domsleigh_load_pcps_json(const std::string &processor) {
  py::gil_scoped_acquire gil;
  py::object mod = py::module_::import_("domsleigh");
  py::object spec = mod.attr("load_pcps")(processor);
  return py::cast<std::string>(spec.attr("dumps")("json"));
}

static std::string domsleigh_load_pdps_json(const std::string &processor) {
  py::gil_scoped_acquire gil;
  py::object mod = py::module_::import_("domsleigh");
  py::object spec = mod.attr("load_pdps")(processor);
  return py::cast<std::string>(spec.attr("dumps")("json"));
}

static std::string domsleigh_request_json(const std::string &processor,
                                          const std::string &item) {
  py::gil_scoped_acquire gil;
  py::object mod = py::module_::import_("domsleigh");
  py::object builder_type = mod.attr("RequestBuilder");
  py::object items_type = mod.attr("Items");
  py::object builder = builder_type(processor);
  builder.attr("add_output_item")(items_type(item.c_str()));
  py::object result = builder.attr("run")();
  return py::cast<std::string>(result.attr("dumps")());
}

DOMPYBIND_MODULE(_domsleigh_nb, m) {
  m.doc() = "DomPyBind bridge for DomSLEIGH PCPS/PDPS requests";
  m.def("load_pcps_json", &domsleigh_load_pcps_json);
  m.def("load_pdps_json", &domsleigh_load_pdps_json);
  m.def("request_json", &domsleigh_request_json);
}
