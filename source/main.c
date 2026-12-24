#include "main.h"

#include <assert.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pthread.h>
#include <unistd.h>

#include "args.h"
#include "core/cpu.h"
#include "core/mem.h"
#include "core/io.h"
#include "core/ipm.h"
#include "io/dbgcon.h"
#include "io/tty.h"

static struct {
	options_t options;
	cpu_t cpu;
	io_t io;
} state;

static atomic_bool running = true;
bool is_running(void) { return atomic_load(&running); }
void stop_running(void) { atomic_store(&running, false); }

static void cleanup(void) {
	stop_running(); // Cooperative shutdown signal (making sure)

	// assert(dbgcon_close(state.io));
	// assert(tty_close(state.io));

	cpu_del(state.cpu);
}

static void graceful_exit(int sigid) {
	fprintf(stderr, "Caught signal: %s\n", strsignal(sigid));
	exit(EXIT_FAILURE);
}

int main(int argc, char **argv) {
	args_parse(argc, argv, &state.options);
	atexit(cleanup);

	// Exit gracefully on SIGINT
	struct sigaction sig_int;
	sig_int.sa_handler = graceful_exit;
	sigemptyset(&sig_int.sa_mask);
	sigaddset(&sig_int.sa_mask, SIGINT);
	sig_int.sa_flags = 0;
	sigaction(SIGINT, &sig_int, NULL);

	mem_t mem = mem_new(state.options.file);
	state.io = io_new();

	// Prevent threads from trying to handle signals
	// Signal mask is inherited by spawned threads
	sigset_t signal_mask; sigemptyset(&signal_mask);
	sigaddset(&signal_mask, SIGINT);
	pthread_sigmask(SIG_BLOCK, &signal_mask, NULL);
	{ // <- Spawn threads inside this block
		// assert(dbgcon_setup(io));
		// assert(tty_setup(io, &cpu, options.port, options.ttys));
		state.cpu = cpu_new(mem, state.io);
	}
	// Revert the mask so that main thread gets to handle the signals
	pthread_sigmask(SIG_UNBLOCK, &signal_mask, NULL);

	cpu_advance(state.cpu, UINT64_MAX);

	for(uint64_t old_count = 0; is_running(); ) {
		sleep(1);
		uint64_t new_count = cpu_get_cycles(state.cpu);
		float freq_mhz = (new_count - old_count) / 1e6;
		fprintf(stderr, "%.1f MHz\n", freq_mhz);
		old_count = new_count;
	}

	exit(EXIT_SUCCESS);
}
