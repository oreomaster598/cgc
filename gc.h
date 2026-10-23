#ifndef GC
#define GC

#include <stdlib.h>
#ifdef DEBUG_GC
#include <time.h>
#include <stdio.h>
#endif

#define null (void*)0

#define true 1
#define false 0

#define GCHandleFlags_None 0b00000000
#define GCHandleFlags_Mark 0b00000001
#define GCHandleFlags_Root 0b00000010

#define CollectionThreshold 0.8
#define GrowthFactor 2
#define ShrinkFactor 1

typedef struct gc_handle_t
{
	int size;
	void* ptr;
	char flags;
	struct gc_handle_t* next;
	void(*dtor)(void*);
} gc_handle_t;


typedef struct gc_t
{
	int size_factor;
	int capacity;
	int count;
	int sweep_limit;
	void* stack;
	gc_handle_t** handles;
} gc_t;


typedef unsigned long long uint64;
typedef unsigned int uint32;
typedef unsigned short uint16;

typedef long long int64;
typedef int int32;
typedef short int16;

typedef char byte;
typedef signed char sbyte;

typedef char bool;




uint64 gc_hash(void* ptr);
gc_t* gc_create(void* stack);
void gc_hashmap_resize(gc_t* list, int factor);
bool gc_gashmap_fit(gc_t* list);
gc_handle_t* gc_allocate_handle(int size);
bool gc_hashmap_remove(gc_t* list, void* ptr, bool allow_resize);
gc_handle_t* gc_hashmap_get(gc_t* map, void* ptr);
gc_handle_t* gc_hashmap_put(gc_t* map, int size);
void gc_mark_handle(gc_t* map, void* ptr);
void gc_mark_stack(gc_t* map);
size_t gc_sweep(gc_t* map);
#ifdef DEBUG_GC
void gc_list_handles(gc_t* map);
#endif
void gc_collect(gc_t* gc);
void* gc_alloc(gc_t* gc, int size);
void* gc_alloc_ex(gc_t* gc, int size, void(*dtor)(void*));
void gc_free(gc_t* gc);
void gc_delete(gc_t* gc, void* ptr);

#ifdef GC_IMPL

int primes[] =
{
	1,
	11,
	23,
	47,
	97,
	197,
	397,
	797,
	1597,
	3197,
	6397,
	12797,
	25597,
	51197,
	102397,
	204797,
	409597,
	819197,
	1638397,
	3276797,
	6553597,
	13107197,
	26214397,
	52428797,
	104857597,
	209715197,
	419430397,
	838860797,
	1677721597
};

uint64 gc_hash(void* ptr) {
	return (uint64)((13 * (uint64)ptr) ^ ((uint64)ptr >> 15));
}

gc_t* gc_create(void* stack)
{
	gc_t* map = calloc(1, sizeof(gc_t));
	map->size_factor = 1;
	map->capacity = primes[1];
	map->count = 0;
	map->handles = calloc(primes[1], sizeof(gc_handle_t*));
	map->sweep_limit = CollectionThreshold * map->capacity;
	map->stack = stack;
	return map;
}

void gc_hashmap_resize(gc_t* list, int factor)
{
	if (factor <= 1) {
		return;
	}

	int new_capacity = primes[factor];
#ifdef DEBUG_GC
	printf("[GC] Resizing Hashmap to %d handles\n", new_capacity);
#endif
	gc_handle_t** resized = calloc(new_capacity, sizeof(gc_handle_t*));

	for (size_t i = 0; i < list->capacity; ++i) {
		gc_handle_t* node = list->handles[i];
		while (node) {
			gc_handle_t* next_node = node->next;

			size_t new_index = gc_hash(node->ptr) % new_capacity;

			node->next = resized[new_index];
			resized[new_index] = node;

			node = next_node;
		}
	}
	free(list->handles);
	list->handles = resized;
	list->capacity = new_capacity;
	list->size_factor = factor;
	list->sweep_limit = list->count + CollectionThreshold * (list->capacity - list->count);
}
bool gc_gashmap_fit(gc_t* list)
{
	double load_factor = (double)list->count / (double)list->capacity;
	while (load_factor > 0.85) {

		gc_hashmap_resize(list, list->size_factor + GrowthFactor);
		return true;
	}
	while (load_factor <= 0.15) {
		gc_hashmap_resize(list, list->size_factor - ShrinkFactor);
		return true;
	}
	return false;
}

gc_handle_t* gc_allocate_handle(int size)
{
	gc_handle_t* handle = calloc(1, sizeof(gc_handle_t) + size);

	handle->ptr = (void*)handle + sizeof(gc_handle_t);
	handle->flags = GCHandleFlags_None;
	handle->next = null;
	handle->size = size;
	handle->dtor = null;

	return handle;
}
bool gc_hashmap_remove(gc_t* list, void* ptr, bool allow_resize)
{
	// ignores unknown keys
	size_t index = gc_hash(ptr) % list->capacity;
	gc_handle_t* cur = list->handles[index];
	gc_handle_t* bak = list->handles[index];
	gc_handle_t* prev = NULL;
	gc_handle_t* next;

	while (cur)
	{

		if (cur->ptr == ptr)
		{
			// found it
			if (!prev) {
				// first item in list
				list->handles[index] = cur->next;
			}
			else {
				// not the first item in the list
				prev->next = cur->next;
			}
			if (allow_resize) {
				gc_gashmap_fit(list);
			}
			//free(cur);
			list->count--;
			return true;
		}
		else {
			// move on
			prev = cur;
		}
		cur = cur->next;
	}
	return false;
}
gc_handle_t* gc_hashmap_get(gc_t* map, void* ptr)
{
	int index = gc_hash(ptr) % map->capacity;

	gc_handle_t* handle = map->handles[index];

	while (handle) {
		if (handle->ptr == ptr) {
			return handle;
		}
		handle = handle->next;
	}

	return handle;
}

gc_handle_t* gc_hashmap_put(gc_t* map, int size)
{
	gc_handle_t* new_handle = gc_allocate_handle(size);


	int index = gc_hash(new_handle->ptr) % map->capacity;


	gc_handle_t* handle = map->handles[index];

	if (handle)
	{
		new_handle->next = handle;
	}

	map->handles[index] = new_handle;
	map->count++;

	gc_gashmap_fit(map);
	return new_handle;
}


void gc_mark_handle(gc_t* map, void* ptr)
{
	gc_handle_t* handle = gc_hashmap_get(map, ptr);

	if (handle && !(handle->flags & GCHandleFlags_Mark))
	{

		handle->flags |= GCHandleFlags_Mark;
//		printf("marked %p: %d\n", handle->ptr, handle->size);

		for (char* p = (char*)handle->ptr; p <= (char*)handle->ptr + handle->size - sizeof(void*); p += sizeof(void*)) {

			gc_mark_handle(map, *(void**)p);
		}
	}
}

void gc_mark_stack(gc_t* map)
{
	void* bottom = map->stack;
	void* top = &bottom;//__builtin__frame_address(0);


#ifdef DEBUG_GC
	long start = clock();
	printf("[GC] Marking Stack size: %d\n", bottom - top);
#endif
	if (top == bottom)
		return;
	if (bottom > top)
	{
		for (char* j = (char*)bottom; j >= (char*)top; j -= sizeof(void*))
		{
			gc_mark_handle(map, *(void**)j);
		}
	}
	else
	{
		for (char* j = (char*)top; j <= (char*)bottom; j += sizeof(void*))
		{
			gc_mark_handle(map, *(void**)j);
		}
	}


#ifdef DEBUG_GC
	printf("[GC] Marked stack in %dms\n", clock() - start);
#endif
}


size_t gc_sweep(gc_t* map)
{
#ifdef DEBUG_GC
	long start = clock();
	printf("[GC] Sweeping handles\n");
#endif
	int marked = 0;
	size_t total = 0;
	for (size_t i = 0; i < map->capacity; ++i) {
		gc_handle_t* chunk = map->handles[i];
		gc_handle_t* next = NULL;

		while (chunk) {
			if (chunk->flags & GCHandleFlags_Mark) {
				chunk->flags &= ~GCHandleFlags_Mark;
				chunk = chunk->next;
				marked++;
			}
			else {
				total++;

				if (chunk->dtor)
					chunk->dtor(chunk->ptr);

				next = chunk->next;

				gc_hashmap_remove(map, chunk->ptr, false);

				free(chunk);

				chunk = next;


			}
		}
	}
#ifdef DEBUG_GC
	printf("[GC] %d handles marked\n", marked);

	printf("[GC] Swept %d handles in %dms\n", total, clock() - start);
#endif
	return total;
}
#ifdef DEBUG_GC
void gc_list_handles(gc_t* map)
{

	long start = clock();
	printf("[GC] Listing handles\n");
	for (size_t i = 0; i < map->capacity; ++i) {
		gc_handle_t* chunk = map->handles[i];
		gc_handle_t* next = NULL;

		while (chunk) {
			printf("Handle: %p, Size: %d\n", chunk->ptr, chunk->size);
			chunk = next;		
		}
	}
}
#endif

void gc_collect(gc_t* gc)
{
	bool from_alloc = gc->count > gc->sweep_limit; // was this collection triggered by an allocation

#ifdef DEBUG_GC
	printf("[GC] Collection triggered. %d/%d handles, forced: %d\n", gc->count, gc->capacity, !from_alloc);
#endif

	gc_mark_stack(gc);
	if (!gc_sweep(gc) && from_alloc)
	{
		gc_hashmap_resize(gc, gc->size_factor + GrowthFactor);
	}
}

void* gc_alloc(gc_t* gc, int size)
{
	if (gc->count > gc->sweep_limit)
		gc_collect(gc);

	gc_handle_t* handle = gc_hashmap_put(gc, size);

	if (!handle)
	{
		return NULL;
	}


	return handle->ptr;
}
void* gc_alloc_ex(gc_t* gc, int size, void(*dtor)(void*))
{
	if (gc->count > gc->sweep_limit)
		gc_collect(gc);

	gc_handle_t* handle = gc_hashmap_put(gc, size);

	if (!handle)
	{
		return NULL;
	}

	handle->dtor = dtor;
	return handle->ptr;
}
void gc_free(gc_t* gc)
{
	size_t total = 0;
	for (size_t i = 0; i < gc->capacity; ++i) {
		gc_handle_t* chunk = gc->handles[i];
		while (chunk) {
			gc_handle_t* next = chunk->next;

			if (chunk->dtor)
				chunk->dtor(chunk->ptr);

			free(chunk);

			total++;

			chunk = next;
		}
	}
#ifdef DEBUG_GC
	printf("Freed %d objects\n", total);
#endif // DEBUG_GC

	free(gc->handles);
	free(gc);
}
void gc_delete(gc_t* gc, void* ptr)
{
	if(gc_hashmap_remove(gc, ptr, true))
		free(ptr - sizeof(gc_handle_t));
#ifdef DEBUG_GC
	else
		printf("[GC] Invalid Pointer %p\n", ptr);
#endif // DEB
}
#endif // GC_IMPL
#endif // GC
