# LocalizationRuntime

Level 6 owns the runtime localization contract used by games and host applications. It loads locale catalogs, resolves translation keys, applies fallback behavior, interpolates named parameters, selects plural forms, and exposes text direction to presentation layers.

Catalogs are UTF-8 JSON objects with locale, direction (ltr or rtl), and entries. Entries are strings or plural-form objects containing an other form. English is the recommended source/fallback catalog. Missing keys fall back to the configured fallback catalog and then to the key itself. Catalog loading is transactional: malformed data never replaces a previously loaded catalog.

Plural categories are zero, one, two, few, many, and other. The runtime implements Arabic and Russian/Ukrainian rules plus a default one/other rule. Other locale-specific CLDR rules remain a future extension. Rendering layers are responsible for glyph shaping and bidirectional layout; this runtime exposes TextDirection and never reverses Unicode strings.

Machine translation is deliberately outside the runtime and must pass through the Studio human-review workflow before catalog publication.
