/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 */

/* Caitoa release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 */

// #ifdef MM_PAGING
/*
 * PAGING based Memory Management
 * Memory physical module mm/mm-memphy.c  (owner: M2)
 *
 * Frame bookkeeping contract:
 *   free_fp_list : frames available for allocation
 *   used_fp_list : frames handed out by MEMPHY_get_freefp()
 *   MEMPHY_put_freefp() only accepts a frame that is on used_fp_list, so
 *   double free and out-of-range frame numbers are rejected (-1).
 *   All list operations are protected by one file-static mutex.
 */

#include "mm.h"
#include "mm64.h"
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Protects free_fp_list / used_fp_list of every MEMPHY device. */
static pthread_mutex_t memphy_lock = PTHREAD_MUTEX_INITIALIZER;

/* Max number of non-zero bytes printed by MEMPHY_dump() */
#define MEMPHY_DUMP_MAX_BYTES 256

/* Valid byte address of a device? */
static int memphy_addr_ok(struct memphy_struct *mp, addr_t addr)
{
   if (mp == NULL || mp->storage == NULL || mp->maxsz <= 0)
      return 0;
   return addr < (addr_t)mp->maxsz;
}

/*
 *  MEMPHY_mv_csr - move MEMPHY cursor
 *  @mp: memphy struct
 *  @offset: offset
 */
int MEMPHY_mv_csr(struct memphy_struct *mp, addr_t offset)
{
   if (mp == NULL || mp->maxsz <= 0)
      return -1;

   mp->cursor = (int)(offset % (addr_t)mp->maxsz);

   return 0;
}

/*
 *  MEMPHY_seq_read - read MEMPHY device
 *  @mp: memphy struct
 *  @addr: address
 *  @value: obtained value
 */
int MEMPHY_seq_read(struct memphy_struct *mp, addr_t addr, BYTE *value)
{
   if (mp == NULL || value == NULL)
      return -1;

   if (mp->rdmflg)
      return -1; /* Not compatible mode for sequential read */

   if (!memphy_addr_ok(mp, addr))
      return -1;

   MEMPHY_mv_csr(mp, addr);
   *value = (BYTE)mp->storage[addr];

   return 0;
}

/*
 *  MEMPHY_read read MEMPHY device
 *  @mp: memphy struct
 *  @addr: address
 *  @value: obtained value
 */
int MEMPHY_read(struct memphy_struct *mp, addr_t addr, BYTE *value)
{
   if (mp == NULL || value == NULL)
      return -1;

   if (!memphy_addr_ok(mp, addr))
      return -1;

   if (mp->rdmflg)
      *value = mp->storage[addr];
   else /* Sequential access device */
      return MEMPHY_seq_read(mp, addr, value);

   return 0;
}

/*
 *  MEMPHY_seq_write - write MEMPHY device
 *  @mp: memphy struct
 *  @addr: address
 *  @data: written data
 */
int MEMPHY_seq_write(struct memphy_struct *mp, addr_t addr, BYTE value)
{
   if (mp == NULL)
      return -1;

   if (mp->rdmflg)
      return -1; /* Not compatible mode for sequential write */

   if (!memphy_addr_ok(mp, addr))
      return -1;

   MEMPHY_mv_csr(mp, addr);
   mp->storage[addr] = value;

   return 0;
}

/*
 *  MEMPHY_write-write MEMPHY device
 *  @mp: memphy struct
 *  @addr: address
 *  @data: written data
 */
int MEMPHY_write(struct memphy_struct *mp, addr_t addr, BYTE data)
{
   if (mp == NULL)
      return -1;

   if (!memphy_addr_ok(mp, addr))
      return -1;

   if (mp->rdmflg)
      mp->storage[addr] = data;
   else /* Sequential access device */
      return MEMPHY_seq_write(mp, addr, data);

   return 0;
}

/*
 *  MEMPHY_format-format MEMPHY device
 *  @mp: memphy struct
 *
 *  Precondition: free_fp_list/used_fp_list are NULL (init_memphy does it).
 *  Builds the free list 0,1,...,numfp-1. On failure the lists stay empty.
 */
int MEMPHY_format(struct memphy_struct *mp, int pagesz)
{
   struct framephy_struct *head = NULL, *tail = NULL, *node;
   int numfp, iter;

   if (mp == NULL || pagesz <= 0 || mp->maxsz <= 0)
      return -1;

   numfp = mp->maxsz / pagesz;
   if (numfp <= 0)
      return -1;

   for (iter = 0; iter < numfp; iter++)
   {
      node = malloc(sizeof(struct framephy_struct));
      if (node == NULL)
      {
         /* roll back everything allocated so far */
         while (head != NULL)
         {
            node = head->fp_next;
            free(head);
            head = node;
         }
         return -1;
      }
      node->fpn = iter;
      node->fp_next = NULL;
      node->owner = NULL;

      if (tail == NULL)
         head = node;
      else
         tail->fp_next = node;
      tail = node;
   }

   pthread_mutex_lock(&memphy_lock);
   mp->free_fp_list = head;
   mp->used_fp_list = NULL;
   pthread_mutex_unlock(&memphy_lock);

   return 0;
}

/*
 *  MEMPHY_get_freefp - take one free frame
 *  Returns 0 and the frame number in *retfpn, or -1 when no frame is left.
 *  The node moves to used_fp_list (no malloc/free churn).
 */
int MEMPHY_get_freefp(struct memphy_struct *mp, addr_t *retfpn)
{
   struct framephy_struct *fp;

   if (mp == NULL || retfpn == NULL)
      return -1;

   pthread_mutex_lock(&memphy_lock);
   fp = mp->free_fp_list;
   if (fp == NULL)
   {
      pthread_mutex_unlock(&memphy_lock);
      return -1;
   }

   mp->free_fp_list = fp->fp_next;

   fp->fp_next = mp->used_fp_list;
   mp->used_fp_list = fp;
   *retfpn = fp->fpn;
   pthread_mutex_unlock(&memphy_lock);

   return 0;
}

/*
 *  MEMPHY_dump - print a short summary (never the whole storage)
 */
int MEMPHY_dump(struct memphy_struct *mp)
{
   int nfree = 0, nused = 0, shown = 0;
   struct framephy_struct *fp;
   addr_t addr;

   if (mp == NULL)
      return -1;

   pthread_mutex_lock(&memphy_lock);
   for (fp = mp->free_fp_list; fp != NULL; fp = fp->fp_next)
      nfree++;
   for (fp = mp->used_fp_list; fp != NULL; fp = fp->fp_next)
      nused++;
   pthread_mutex_unlock(&memphy_lock);

   printf("===== PHYSICAL MEMORY DUMP =====\n");
   printf("size=%d bytes, mode=%s, free frames=%d, used frames=%d\n",
          mp->maxsz, mp->rdmflg ? "random" : "sequential", nfree, nused);

   if (mp->storage != NULL)
   {
      for (addr = 0; addr < (addr_t)mp->maxsz; addr++)
      {
         if (mp->storage[addr] == 0)
            continue;
         if (shown == MEMPHY_DUMP_MAX_BYTES)
         {
            printf("... (more non-zero bytes not shown)\n");
            break;
         }
         printf("BYTE %08llx: %d\n", (unsigned long long)addr,
                (int)(unsigned char)mp->storage[addr]);
         shown++;
      }
   }
   printf("===== PHYSICAL MEMORY END-DUMP =====\n");

   return 0;
}

/*
 *  MEMPHY_put_freefp - give a frame back
 *  Returns 0, or -1 if @fpn is not currently allocated from this device
 *  (double free, never allocated, or out of range).
 */
int MEMPHY_put_freefp(struct memphy_struct *mp, addr_t fpn)
{
   struct framephy_struct **pp, *fp;

   if (mp == NULL)
      return -1;

   pthread_mutex_lock(&memphy_lock);
   for (pp = &mp->used_fp_list; *pp != NULL; pp = &(*pp)->fp_next)
   {
      if ((*pp)->fpn == fpn)
         break;
   }

   fp = *pp;
   if (fp == NULL)
   {
      pthread_mutex_unlock(&memphy_lock);
      return -1;
   }

   *pp = fp->fp_next; /* unlink from used list */
   fp->owner = NULL;
   fp->fp_next = mp->free_fp_list;
   mp->free_fp_list = fp;
   pthread_mutex_unlock(&memphy_lock);

   return 0;
}

/*
 *  Init MEMPHY struct
 *  Returns 0 on success (a device of size 0 is valid: it is "deactivated"
 *  and has no frames), -1 on error. On error the device is left empty and
 *  safe to use (every access/alloc just fails).
 *  Note: memphy_struct.maxsz is an int, so sizes above INT_MAX are rejected.
 */
int init_memphy(struct memphy_struct *mp, addr_t max_size, int randomflg)
{
   int pagesz;

   if (mp == NULL)
      return -1;

   /* Never trust the caller's (possibly uninitialized) struct */
   mp->storage = NULL;
   mp->maxsz = 0;
   mp->cursor = 0;
   mp->free_fp_list = NULL;
   mp->used_fp_list = NULL;
   mp->rdmflg = (randomflg != 0) ? 1 : 0;

   if (max_size == 0)
      return 0; /* deactivated device */

   if (max_size > (addr_t)INT_MAX)
   {
      fprintf(stderr, "init_memphy: size %llu too large (max %d)\n",
              (unsigned long long)max_size, INT_MAX);
      return -1;
   }

#ifdef MM64
   pagesz = PAGING64_PAGESZ;
#else
   pagesz = PAGING_PAGESZ;
#endif

   if (max_size < (addr_t)pagesz)
   {
      fprintf(stderr,
              "init_memphy: size %llu is smaller than one page (%d bytes), "
              "no frame available\n",
              (unsigned long long)max_size, pagesz);
      return -1;
   }

   mp->storage = (BYTE *)calloc((size_t)max_size, sizeof(BYTE));
   if (mp->storage == NULL)
   {
      fprintf(stderr, "init_memphy: out of memory for %llu bytes\n",
              (unsigned long long)max_size);
      return -1;
   }
   mp->maxsz = (int)max_size;

   if (MEMPHY_format(mp, pagesz) < 0)
   {
      free(mp->storage);
      mp->storage = NULL;
      mp->maxsz = 0;
      return -1;
   }

   return 0;
}

// #endif
