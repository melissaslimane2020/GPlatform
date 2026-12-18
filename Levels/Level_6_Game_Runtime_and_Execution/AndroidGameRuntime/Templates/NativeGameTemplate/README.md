# Native Game Template

Defines the minimal native game entry/composition contract expected by an exported Android application. It loads the exported runtime configuration and cooked game package, constructs the Level 6 host, connects Level 5 renderer and Level 7 audio through published contracts, and shuts down safely. It must not embed editor-only code or duplicate the game loop.
