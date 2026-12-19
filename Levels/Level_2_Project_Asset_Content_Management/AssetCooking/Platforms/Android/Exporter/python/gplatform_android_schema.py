"""Single source of truth for Android JSON Schema 2020-12 validation."""
from __future__ import annotations

import json
from pathlib import Path
from typing import Any
from urllib.parse import urldefrag, urljoin

SCHEMA_DIR = Path(__file__).resolve().parents[1] / "schema"


class SchemaContractError(ValueError):
    """A schema document or instance violates its published contract."""


def _jsonschema():
    try:
        from jsonschema import Draft202012Validator, FormatChecker, RefResolver
    except ImportError as exc:
        raise SchemaContractError(
            "Android schema validation requires jsonschema==4.24.0; install the Android test requirements."
        ) from exc
    return Draft202012Validator, FormatChecker, RefResolver


def _read_catalog() -> dict[str, dict[str, Any]]:
    catalog = {}
    for path in sorted(SCHEMA_DIR.glob("*.schema.json")):
        try:
            schema = json.loads(path.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError) as exc:
            raise SchemaContractError(f"Cannot parse schema {path.name}: {exc}") from exc
        if not isinstance(schema, dict):
            raise SchemaContractError(f"Schema {path.name} must be a JSON object")
        catalog[path.name] = schema
    return catalog


def _schema_store() -> dict[str, dict[str, Any]]:
    catalog = _read_catalog()
    store = {}
    for filename, schema in catalog.items():
        store[filename] = schema
        if isinstance(schema.get("$id"), str):
            store[schema["$id"]] = schema
            store[urljoin(schema["$id"], filename)] = schema
    # The profile schema intentionally references the export schema by a
    # repository filename URI. Resolve that alias locally; never fetch a URL.
    for owner_name, owner in catalog.items():
        owner_id = owner.get("$id")
        if not isinstance(owner_id, str):
            continue
        def register(value):
            if isinstance(value, dict):
                ref = value.get("$ref")
                if isinstance(ref, str) and not ref.startswith("#"):
                    absolute = urljoin(owner_id, ref)
                    base_uri, _ = urldefrag(absolute)
                    target_name = base_uri.rsplit("/", 1)[-1]
                    target = catalog.get(target_name)
                    if target is not None:
                        store[base_uri] = target
                for child in value.values():
                    register(child)
            elif isinstance(value, list):
                for child in value:
                    register(child)
        register(owner)
    return store


def load_schema(name: str) -> dict[str, Any]:
    schema = _read_catalog().get(name)
    if schema is None:
        raise SchemaContractError(f"Android schema not found: {name}")
    validator, _, _ = _jsonschema()
    try:
        validator.check_schema(schema)
    except Exception as exc:
        raise SchemaContractError(f"Invalid JSON Schema {name}: {exc}") from exc
    return schema


def validate_instance(instance: Any, name: str, label: str = "document") -> None:
    validator_type, format_checker, resolver_type = _jsonschema()
    schema = load_schema(name)
    resolver = resolver_type.from_schema(schema, store=_schema_store())
    validator = validator_type(schema, resolver=resolver, format_checker=format_checker())
    errors = sorted(
        validator.iter_errors(instance),
        key=lambda error: (list(map(str, error.absolute_path)), error.message),
    )
    if errors:
        first = errors[0]
        pointer = "/" + "/".join(
            str(part).replace("~", "~0").replace("/", "~1") for part in first.absolute_path
        )
        details = f"{pointer or '/'}: {first.message}"
        if len(errors) > 1:
            details += f" (and {len(errors) - 1} more schema violation(s))"
        raise SchemaContractError(f"{label} violates {name}: {details}")


def validate_catalog() -> list[str]:
    """Meta-validate every checked-in schema and resolve every local/relative reference."""
    validator_type, _, _ = _jsonschema()
    schemas = _read_catalog()
    ids = {}
    for name, schema in schemas.items():
        try:
            validator_type.check_schema(schema)
        except Exception as exc:
            raise SchemaContractError(f"Schema {name} is not Draft 2020-12 valid: {exc}") from exc
        schema_id = schema.get("$id")
        if not isinstance(schema_id, str) or not schema_id:
            raise SchemaContractError(f"Schema {name} has no stable $id")
        if schema_id in ids:
            raise SchemaContractError(f"Duplicate schema $id {schema_id}: {ids[schema_id]} and {name}")
        ids[schema_id] = name

    store = _schema_store()
    for owner, schema in schemas.items():
        owner_id = schema["$id"]
        def walk(value):
            if isinstance(value, dict):
                ref = value.get("$ref")
                if isinstance(ref, str):
                    absolute = urljoin(owner_id, ref)
                    base_uri, fragment = urldefrag(absolute)
                    target = schema if ref.startswith("#") else store.get(base_uri)
                    if target is None:
                        raise SchemaContractError(f"Unresolved schema reference {ref} in {owner}")
                    node: Any = target
                    if fragment:
                        if not fragment.startswith("/"):
                            raise SchemaContractError(f"Unsupported JSON Pointer fragment {ref} in {owner}")
                        for token in fragment[1:].split("/"):
                            token = token.replace("~1", "/").replace("~0", "~")
                            if isinstance(node, dict) and token in node:
                                node = node[token]
                            elif isinstance(node, list) and token.isdigit() and int(token) < len(node):
                                node = node[int(token)]
                            else:
                                raise SchemaContractError(f"Unresolved schema reference {ref} in {owner}")
                for child in value.values():
                    walk(child)
            elif isinstance(value, list):
                for child in value:
                    walk(child)
        walk(schema)
    return sorted(schemas)
