# Notifications
ConfigurationWatcher snapshots callbacks under its mutex and invokes them after releasing the lock; callback exceptions are isolated.
