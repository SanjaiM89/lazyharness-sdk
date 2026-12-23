#pragma once

#include <csignal>
#include <functional>

namespace lazycode::util::process_signal {

using Handler = std::function<void()>;

// Install once at process startup. Removing subscribers never restores the
// signal's default action. When the signal arrives with no subscribers, the
// unavailable handler runs instead.
void install(int signal, Handler unavailable);

// Subscribe only to an installed signal. The returned cleanup removes this
// subscriber, not the process handler. Subscribing to a signal that was
// never installed is a no-op whose cleanup does nothing.
std::function<void()> subscribe(int signal, Handler listener);

}  // namespace lazycode::util::process_signal
