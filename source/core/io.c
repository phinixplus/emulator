#include "io.h"

#include <stdio.h>
#include <stdlib.h>

#include <pthread.h>

// IO Registry Section //

typedef struct io_registry {
	io_callback_t read_callbacks[(1u << IO_ADDR_BITS)];
	io_callback_t write_callbacks[(1u << IO_ADDR_BITS)];
	void *read_contexts[(1u << IO_ADDR_BITS)];
	void *write_contexts[(1u << IO_ADDR_BITS)];
} io_registry_t;

io_t io_new(void) {
	io_t io = calloc(1, sizeof(io_registry_t));
	return io;
}

void io_del(io_t io) {
	free(io);
}

bool io_try_attach(
	io_t io, uint16_t port, io_type_t type,
	io_callback_t callback, void *context
) {
	port = EXTRACT(port, IO_ADDR_BITS, 0);

	if((type & IO_READONLY) && io->read_callbacks[port] != NULL) return false;
	if((type & IO_WRITEONLY) && io->write_callbacks[port] != NULL) return false;

	if(type & IO_READONLY) {
		io->read_callbacks[port] = callback;
		io->read_contexts[port] = context;
	}

	if(type & IO_WRITEONLY) {
		io->write_callbacks[port] = callback;
		io->write_contexts[port] = context;
	}

	return true;
}

bool io_try_detach(
	io_t io, uint16_t port, io_type_t type,
	io_callback_t *ret_callback, void **ret_context
) {
	port = EXTRACT(port, IO_ADDR_BITS, 0);

	if((type & IO_READONLY) && io->read_callbacks[port] == NULL) return false;
	if((type & IO_WRITEONLY) && io->write_callbacks[port] == NULL) return false;
	if(type == IO_READWRITE) {
		if(io->read_callbacks[port] != io->write_callbacks[port]) return false;
		if(io->read_contexts[port] != io->write_contexts[port]) return false;
	}

	if(type & IO_READONLY) {
		if(ret_callback != NULL) *ret_callback = io->read_callbacks[port];
		if(ret_context != NULL) *ret_context = io->read_contexts[port];
		io->read_callbacks[port] = NULL;
		io->read_contexts[port] = NULL;
	}

	if(type & IO_WRITEONLY) {
		if(ret_callback != NULL) *ret_callback = io->write_callbacks[port];
		if(ret_context != NULL) *ret_context = io->write_contexts[port];
		io->read_callbacks[port] = NULL;
		io->read_contexts[port] = NULL;
	}

	return true;
}

uint32_t io_read(io_t io, uint16_t port) {
	port = EXTRACT(port, IO_ADDR_BITS, 0);

	io_callback_t callback = io->read_callbacks[port];
	void *context = io->read_contexts[port];
	if(callback == NULL) {
		int hexits = (IO_ADDR_BITS - 1) / 4 + 1;
		fprintf(stderr, "Read from unassigned port %0*xh\n", hexits, port);
		return 0;
	}

	uint32_t value = 0;
	callback(false, &value, context);
	return value;
}

void io_write(io_t io, uint16_t port, uint32_t value) {
	port = EXTRACT(port, IO_ADDR_BITS, 0);

	io_callback_t callback = io->write_callbacks[port];
	void *context = io->write_contexts[port];
	if(callback == NULL) {
		int hexits = (IO_ADDR_BITS - 1) / 4 + 1;
		fprintf(stderr, "Write to unassigned port %0*xh\n", hexits, port);
		return;
	}

	callback(true, &value, context);
}

// IO FIFO Section //

typedef struct io_fifo_object {
	pthread_mutex_t mutex;
	uint32_t widx, ridx;
	unsigned depth;
	uint32_t buffer[];
} io_fifo_object_t;

io_fifo_t io_fifo_new(unsigned depth) {
	size_t alloc_size = sizeof (io_fifo_object_t);
	alloc_size += (1ull << depth) * sizeof (uint32_t);
	io_fifo_t fifo = calloc(1, alloc_size);
	if(fifo == NULL) return NULL;
	fifo->depth = depth;
	pthread_mutex_init(&fifo->mutex, NULL);
	return fifo;
}

void io_fifo_del(io_fifo_t fifo) {
	pthread_mutex_destroy(&fifo->mutex);
	free(fifo);
}

bool io_fifo_read(io_fifo_t fifo, uint32_t *data) {
	pthread_mutex_lock(&fifo->mutex);
	if(fifo->widx == fifo->ridx) {
		pthread_mutex_unlock(&fifo->mutex);
		return false;
	}
	*data = fifo->buffer[EXTRACT(fifo->ridx, fifo->depth, 0)];
	fifo->ridx = EXTRACT(fifo->ridx + 1, fifo->depth + 1, 0);
	pthread_mutex_unlock(&fifo->mutex);
	return true;
}

bool io_fifo_write(io_fifo_t fifo, uint32_t *data) {
	pthread_mutex_lock(&fifo->mutex);
	if((fifo->widx ^ fifo->ridx) == (1u << fifo->depth)) {
		pthread_mutex_unlock(&fifo->mutex);
		return false;
	}
	fifo->buffer[EXTRACT(fifo->widx, fifo->depth, 0)] = *data;
	fifo->widx = EXTRACT(fifo->widx + 1, fifo->depth + 1, 0);
	pthread_mutex_unlock(&fifo->mutex);
	return true;
}

uint32_t io_fifo_space_used(io_fifo_t fifo) {
	uint32_t used = 0;
	pthread_mutex_lock(&fifo->mutex);
	if((fifo->widx ^ fifo->ridx) == (1u << fifo->depth)) used = 1 << fifo->depth;
	else used = (fifo->widx - fifo->ridx) & MASK(fifo->depth, 0);
	pthread_mutex_unlock(&fifo->mutex);
	return used;
}

uint32_t io_fifo_space_free(io_fifo_t fifo) {
	uint32_t free = 1u << fifo->depth;
	pthread_mutex_lock(&fifo->mutex);
	if((fifo->widx ^ fifo->ridx) == (1u << fifo->depth)) free = 0;
	else free -= (fifo->widx - fifo->ridx) & MASK(fifo->depth, 0);
	pthread_mutex_unlock(&fifo->mutex);
	return free;
}
