// iu.h
//   by Derek Chiou
//      March 4, 2007
// 

// STUDENTS: YOU ARE ALLOWED TO MODIFY THIS FILE, BUT YOU SHOULDN'T NEED TO MODIFY MUCH, IF ANYTHING.
// for 382N-10
#include<iostream>
#ifndef IU_H
#define IU_H
#include "types.h"
#include "my_fifo.h"
#include "cache.h"
#include "network.h"

typedef struct {
  bool inflight;
  bool dirty;
} control_bits_p;

// in total, we should have 256 * 32 Byte for dir_mem
typedef bool bit_bool_t [2];
typedef bit_bool_t inflight_dirty_bits_t [1024]; // 2048 bits, so 2048/8 = 256 bytes

typedef int one_hot_t;
typedef one_hot_t tracking_info_t [1024]; // 1024*32 bits = 1024*4 bytes = 4096 bytes

typedef int dir_mem_buffer_t [9];

typedef struct {
  bool securedInflightBit;//this buffer managed to set the inflight buffer bit if 1
  net_cmd_t net_cmd_buf;
  int net_cmd_counter;//number of invalidations necessary
  bool completed;
} dir_mem_buf;

typedef struct {
  int tracking_info;
  control_bits_p control_bits;
} directory_information;

#define BUFFER_SIZE 1

class iu_t {
  int node;

  int local_accesses;
  int global_accesses;

  data_t mem[MEM_SIZE];
  data_t dir_mem[DIR_MEM_SIZE];

  inflight_dirty_bits_t inflight_dirty;
  tracking_info_t shared_tracking_info;
  dir_mem_buffer_t dir_mem_buffer[BUFFER_SIZE];

  int buffer_read_pointer;
  int buffer_write_pointer;
  int buffer_current_pointer;

  cache_t *cache;
  network_t *net;

  bool proc_cmd_p;
  proc_cmd_t proc_cmd;

  bool proc_cmd_writeback_p;
  proc_cmd_t proc_cmd_writeback;

  
  
  bool int_net_cmd_p;
  net_cmd_t int_net_cmd_buf;

  // processor side
  void process_proc_request(proc_cmd_t proc_cmd);

  // network side
  void process_net_request(net_cmd_t net_cmd);
  void process_net_reply(net_cmd_t net_cmd);

 public:
  iu_t(int __node);

  void bind(cache_t *c, network_t *n);

  void advance_one_cycle();
  void print_stats();

  // processor side
  bool from_proc(proc_cmd_t pc);
  bool from_proc_writeback(proc_cmd_t pc);
 private:
  // network side
  bool from_net_flag(net_cmd_t nc);
  bool from_net_int(net_cmd_t nc);
  void modify_control_bits(control_bits_p controls, int lca);
  control_bits_p get_control_bits(int lca);
  void store_tracking_info(int lca, int tracking_info);
  int get_tracking_info(int lca);
  void store_to_current_pointer(dir_mem_buf request_buffer);
  dir_mem_buf retrieve_buffer_with_read_pointer();
  void clear_buffer_at_read_pointer();
  dir_mem_buf retrieve_buffer_with_current_pointer();
  void modify_directory_information(directory_information dir_info, int lca, int src);
  directory_information get_directory_information(int lca);
  int set_tracking_info(int tracking_info, int src);
  bool check_tracking_info(int tracking_info, int src);
  int clear_tracking_info(int tracking_info, int src);
  
  // void invalidate_dir_mem(proc_cmd_t pc);
  // void validate_dir_mem(proc_cmd_t pc);
  // void enable_dirty_bit(proc_cmd_t pc);
  // void disable_dirty_bit(proc_cmd_t pc);
  // void modify_tracking_info(int lrc, int src);
  // void clear_tracking_info(int lrc, int src);
  // void clear_all_tracking_info(int lrc);

};
#endif
