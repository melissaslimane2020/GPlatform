# Security model
The redactor scrubs common key/value patterns and string fields whose names include password, secret or token. It is defense in depth, not a complete DLP system. Avoid logging credentials, personal data, access tokens or raw request bodies. Files inherit host filesystem ACLs and permissions.
