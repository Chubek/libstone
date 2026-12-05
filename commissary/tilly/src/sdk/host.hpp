/* host.hpp - native functions the Tilly runtime installs into the host VM.
 *
 * These are the concrete operations behind the standard Tilly libraries:
 * file reads, PEG compilation/parsing, markup construction, and output.  They
 * live outside the SDK proper because they are host policy, not ABI.
 */
#ifndef TILLY_HOST_HPP
#define TILLY_HOST_HPP

#include "ccamr/ccamr.hpp"

struct tilly_executor;

namespace tilly_host {

void install(ccamr::State &state, tilly_executor *executor);
/* Renders `root` and releases the current markup tree. */
std::string take_markup(tilly_executor *executor, size_t root);

} // namespace tilly_host

#endif
