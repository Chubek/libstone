"""ILKERN frontend kernel: lift fekern validation reports into IL diagnostics."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.fekern.gate.selection import KERNEL as GATE_SELECTION
from domainlet.fekern.validation.pattern_exhaustiveness import KERNEL as PATTERN_EXHAUSTIVENESS
from domainlet.fekern.validation.syntactic import SyntacticValidator
from domainlet.fekern.validation.type_mismatch import KERNEL as TYPE_MISMATCH
from domainlet.ilkern._common import as_list, as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _validate_syntax(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    request = as_mapping(data)
    ast = request.get("ast", request)
    report = SyntacticValidator().validate(ast)
    diagnostics = [
        {
            "severity": "error" if error.severity.name == "ERROR" else "warning",
            "code": error.code,
            "message": error.message,
            "node_kind": error.node_kind,
            "span": error.span,
        }
        for error in report.errors
    ]
    return {
        "valid": report.ok(),
        "diagnostics": diagnostics,
        "error_count": report.error_count(),
        "warning_count": report.warning_count(),
    }


def _summarize_frontend_validation(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    request = as_mapping(data)
    diagnostics = [as_mapping(item) for item in as_list(request.get("diagnostics", []))]
    counts: dict[str, int] = {}
    for diagnostic in diagnostics:
        severity = str(diagnostic.get("severity", "error"))
        counts[severity] = counts.get(severity, 0) + 1
    return {
        "diagnostic_count": len(diagnostics),
        "by_severity": counts,
        "valid": counts.get("error", 0) == 0,
    }


def _describe_validation_frontend(_data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {
        "validation_kernels": [
            TYPE_MISMATCH.advertisement,
            PATTERN_EXHAUSTIVENESS.advertisement,
            GATE_SELECTION.advertisement,
        ],
        "syntax_validator": "domainlet.fekern.validation.syntactic.SyntacticValidator",
        "feeds": ["ilkern.verify.ir_verifier", "ilkern.frontend.semantic_import"],
    }


KERNEL = make_kernel(
    "ilkern.frontend.validation_import",
    category="frontend",
    stage="validation",
    operations=("validate_syntax", "summarize_frontend_validation", "describe_validation_frontend"),
    input_types=("ast", "frontend_diagnostics"),
    output_types=("diagnostics", "validation_summary", "validation_contract"),
    description="Lift fekern syntactic and validation reports into ILKERN diagnostics.",
    metadata={
        "dependencies": [
            "domainlet.fekern.validation.syntactic",
            "domainlet.fekern.validation.type_mismatch",
            "domainlet.fekern.validation.pattern_exhaustiveness",
            "domainlet.fekern.gate.selection",
        ]
    },
    executor=dispatched(
        {
            "validate_syntax": _validate_syntax,
            "summarize_frontend_validation": _summarize_frontend_validation,
            "describe_validation_frontend": _describe_validation_frontend,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
