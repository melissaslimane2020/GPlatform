# Threading model

Only JobSystem worker threads execute submitted jobs. Submit is thread-safe and rejects work after shutdown begins. Queue capacity applies to pending queued jobs; blocked producers are released as workers dequeue. Priorities are ordered Critical, High, Normal, Low, Background. Affinity is a 32-bit worker mask and invalid masks are rejected.

Shutdown never attempts unsafe thread termination. Its timeout is diagnostic: workers are still joined to preserve object lifetime. JobGroup cancellation is cooperative and is observed through std::stop_token; a task that ignores its token cannot be forcibly stopped. RuntimeTaskCoordinator waits for every task in a ready batch before advancing the graph; on failure it joins the batch and propagates the first exception.
