// iu.cpp
//   by Derek Chiou
//      March 4, 2007
//      modified Oct. 8, 2023
// 

// STUDENTS: YOU ARE EXPECTED TO MAKE MOST OF YOUR MODIFICATIONS IN THIS FILE.
// for 382N-10
#include<iostream>
#include "types.h"
#include "helpers.h"
#include "my_fifo.h"
#include "cache.h"
#include "iu.h"


iu_t::iu_t(int __node) {
  node = __node;
  for (int i = 0; i < MEM_SIZE; ++i) 
    for (int j = 0; j < CACHE_LINE_SIZE; ++j)
      mem[i][j] = 0;
  //initialize directory information
  for (int i = 0; i < 1024; ++i){
    inflight_dirty[i][0] = false; // inflight
    inflight_dirty[i][1] = false; // dirty
    shared_tracking_info[i] = 0; // tracking info
  }
  //initialize request buffer
  for (int i = 0; i < 8; ++i){
    for (int j = 0; j < 8; ++j){
      dir_mem_buffer[i][j] = 0; // request buffer
    }
  }
  buffer_current_pointer = 0;
  buffer_write_pointer = 0;
  buffer_read_pointer = 0;
  proc_cmd_p = false;
  proc_cmd_writeback_p = false;
  int_net_cmd_p = false;
}

void iu_t::bind(cache_t *c, network_t *n) {
  cache = c;
  net = n;
}

void iu_t::advance_one_cycle() {
  
  if (net->from_net_p(node, PRI0)) {
    process_net_reply(net->from_net(node, PRI0));//receiving pri0
  } else if (proc_cmd_writeback_p) {
    process_proc_request(proc_cmd_writeback);//issuing writeback
  } else if (net->from_net_p(node, PRI1)) {
    process_net_request(net->from_net(node, PRI1));//issuing reply with data, normal
  } else if (int_net_cmd_p) {
    process_net_request(int_net_cmd_buf);//buffer
  } else if (net->from_net_p(node, PRI2)) {
    if (from_net_int(net->from_net(node, PRI2))){//recive an intermediary request
      ERROR ("Failure to write into intermediary request buffer that should be empty");
    }
    process_net_request(int_net_cmd_buf);
  } 
  else if ((!(buffer_read_pointer + BUFFER_SIZE) % (2 * BUFFER_SIZE) == buffer_write_pointer) && (buffer_write_pointer == buffer_current_pointer) && (net->from_net_p(node, PRI3))) {
    if (from_net_flag(net->from_net(node, PRI3))) {
      ERROR ("Failure to write into request buffer that should be empty");
    }
    dir_mem_buf request_buffer = retrieve_buffer_with_current_pointer();
    process_net_request(request_buffer.net_cmd_buf);
    buffer_current_pointer = buffer_read_pointer;
  } else if (!(buffer_read_pointer == buffer_write_pointer)) {
    dir_mem_buf request_buffer = retrieve_buffer_with_current_pointer();
    process_net_request(request_buffer.net_cmd_buf);
  }
  
  // else if (write_ptr == current_ptr && !full){
  //    if ((net->from_net_p(node, PRI3)){
  //       if (from_net_flag(net->from_net(node, PRI3))){
  //          ERROR ("Failure to write into request buffer that should be empty");
  //       }
  //       process_net_request(net_cmd_buf);
  //    } else {
  //       current_pt = read_ptr;
  //       if !empty:
  //          process_net_request(current_ptr_buf);
  //    }
  // } else if (!empty){
  //    process_net_request(current_ptr_buf);
  // }

  //Old code below. Use with caution
  // else if (net_cmd_p) {
  //   process_net_request(net_cmd_buf);//standard request
  // } else if (net->from_net_p(node, PRI3)) {//normal receive
  //   if (from_net_flag(net->from_net(node, PRI3))){
  //     ERROR ("Failure to write into request buffer that should be empty");
  //   }
  //   process_net_request(net_cmd_buf);
  // } 
  else if (proc_cmd_p) {//processor request
    process_proc_request(proc_cmd);
  }

  // check if we can clear the request buffer at read pointer
  if (buffer_read_pointer != buffer_write_pointer) {
    dir_mem_buf request_buffer = retrieve_buffer_with_read_pointer();
    if (request_buffer.completed == true) {
      clear_buffer_at_read_pointer();
      buffer_read_pointer = (buffer_read_pointer + 1) % (2*BUFFER_SIZE);
    }
  }

  // increment the current pointer
  if(!(buffer_read_pointer == buffer_write_pointer)){ // if not empty
    if ((buffer_current_pointer + 1) == buffer_write_pointer){ // if next pointer is write pointer
      buffer_current_pointer = buffer_read_pointer; // reset to read pointer
    }else{
      while(retrieve_buffer_with_current_pointer().completed == true){
        if (buffer_current_pointer + 1 == buffer_write_pointer){
          buffer_current_pointer = buffer_read_pointer; // reset to read pointer
          break;
        }
        buffer_current_pointer = (buffer_current_pointer + 1) % (2*BUFFER_SIZE); // increment
      }
    }
  }
}

// processor side

// this interface method buffers a non-writeback request from the processor, returns true if cannot complete
bool iu_t::from_proc(proc_cmd_t pc) {
  if (!proc_cmd_p) {
    proc_cmd_p = true;
    proc_cmd = pc;

    return(false);
  } else {
    return(true);
  }
}

// this interface method buffers a writeback request from the processor, returns true if cannot complete
bool iu_t::from_proc_writeback(proc_cmd_t pc) {
  if (!proc_cmd_writeback_p) {
    proc_cmd_writeback_p = true;
    proc_cmd_writeback = pc;

    return(false);
  } else {
    return(true);
  }
}

// this interface method buffers a standard request from the net, returns true if cannot complete
bool iu_t::from_net_flag(net_cmd_t nc) {
  if (!((buffer_read_pointer+BUFFER_SIZE) % (2*BUFFER_SIZE)) == (buffer_write_pointer)) {// if not full
    dir_mem_buf cmd_buf;
    cmd_buf.securedInflightBit = false;
    cmd_buf.completed = false;
    cmd_buf.net_cmd_buf = nc;
    cmd_buf.net_cmd_counter = 0;
    store_to_current_pointer(cmd_buf);
    buffer_write_pointer = (buffer_write_pointer + 1) % (2*BUFFER_SIZE);
    
    return(false);
  } else {
    return(true);
  }
}

// this interface method buffers an intermediary request from the net, returns true if cannot complete
bool iu_t::from_net_int(net_cmd_t nc) {
  if (!int_net_cmd_p) {
    int_net_cmd_p = true;
    int_net_cmd_buf = nc;

    return(false);
  } else {
    return(true);
  }
}

void iu_t::process_proc_request(proc_cmd_t pc) {
  
  int dest = gen_node(pc.addr);
  int lcl = gen_local_cache_line(pc.addr);
  int lca = gen_local_addr(pc.addr);
  directory_information dir_info = get_directory_information(lca);
  int tracking_info = dir_info.tracking_info;
  control_bits_p control_bits = dir_info.control_bits;
  directory_information new_dir_info;
  NOTE_ARGS(("%d: addr = %d, dest = %d", node, pc.addr, dest));

  if (dest == node) { // local

    ++local_accesses;
    proc_cmd_p = false; // clear proc_cmd

    //will need to update to take the request buffer if there to prevent collisions
    net_cmd_t net_cmd;

    net_cmd.src = node;
    net_cmd.dest = node;
    net_cmd.proc_cmd = pc;
    
    
    switch(pc.busop) {
    case READ: {
      if (from_net_flag(net_cmd)){
        ERROR ("Failure to write into request buffer that should be empty");
      } else {
        proc_cmd_p = false;
      }
      //assumes writeback buffer emptied before execution of function
      //TODO: check if inflight bit (directory) cleared and not completed
      //TODO:if inflight bit cleared
      //Prevents other buffers from seeing
      //set inflight bit
      //set buffer securedInflightBit
      dir_mem_buf request_buffer = retrieve_buffer_with_current_pointer();
      if (control_bits.inflight == false && request_buffer.completed == false) { // I have not sent it, and no conflict
        //set inflight bit
        //set buffer securedInflightBit
        control_bits.inflight = true;
        request_buffer.securedInflightBit = true;
      }
      
      //TODO: Next check if inflight bit is set and secured inflight bit. This only sets it once now.

      if (control_bits.inflight == true && request_buffer.securedInflightBit == true){

        //check if clean and shared request (read)
        if ((control_bits.dirty == false) && (pc.permit_tag == SHARED)) {
          //if clean and read, just read from local memory


          copy_cache_line(pc.data, mem[lcl]);
          cache->reply(pc);

          //add myself to one hot
          //clear inflight bit 
          //clear securedInflightBit
          //set as completed
          tracking_info |= (1 << node);
          control_bits.inflight = false;
          request_buffer.securedInflightBit = false;
          request_buffer.completed = true;
          
          new_dir_info.control_bits = control_bits;
          new_dir_info.tracking_info = tracking_info;
          
          modify_directory_information(new_dir_info, lca, node);
          store_to_current_pointer(request_buffer);
          return;
        }
        //check if clean and modified request (write)
        else if (!control_bits.dirty && (pc.permit_tag == MODIFIED)){//homesite has newest copy
          //if (empty){
          //  update directory entry with new dest and set as dirty
          //  clear inflight bit 
          //  clear securedInflightBit
          //  set as completed
          //  copy_cache_line(pc.data, mem[lcl]);
          //  cache->reply(pc);
          //  net_cmd_p = false;
          //  return;
          //}
          if((tracking_info == 0) || (tracking_info == (1 << node))){
            tracking_info |= (1 << node);
            control_bits.dirty = true;
            control_bits.inflight = false;
            request_buffer.securedInflightBit = false;
            request_buffer.completed = true;
            copy_cache_line(pc.data, mem[lcl]);
            cache->reply(pc);
            
            new_dir_info.control_bits = control_bits;
            
            new_dir_info.tracking_info = tracking_info;
            modify_directory_information(new_dir_info, lca, node);
            store_to_current_pointer(request_buffer);
            return;
          }
          net_cmd_t net_cmd_inv;
          net_cmd_inv.src = node;
          net_cmd_inv.proc_cmd = pc;
          net_cmd_inv.proc_cmd.busop = INVALIDATE;
          net_cmd_inv.proc_cmd.permit_tag = SHARED;
          // TODO: check that invalidations are being properly sent out with only one directory access
          // for (int i = 0; i < 32; ++i){
          //   if (check_tracking_info(tracking_info, i) && (i != dest)){
          //     net_cmd_inv.dest = i;
          //     if ((net->to_net(node, PRI2, net_cmd_inv))){
          //       net_cmd_counter++;
          //       clear_tracking_info(tracking_info, i); // clearing shared bit one at a time
          //     } else {
          //       return;
          //     }
          //   }
          // }
          for (int i = 0; i < 32; ++i){
            if (check_tracking_info(tracking_info, i) && (i != dest)){
              net_cmd_inv.dest = i;
              if ((net->to_net(node, PRI2, net_cmd_inv))){
                request_buffer.net_cmd_counter++;
                tracking_info = clear_tracking_info(tracking_info, i); // clearing shared bit one at a time
              } else {
                new_dir_info.control_bits = control_bits; 
                new_dir_info.tracking_info = tracking_info;
                modify_directory_information(new_dir_info, lca, node);
                store_to_current_pointer(request_buffer);
                return;
              }
            }
          }
          new_dir_info.control_bits = control_bits;
          new_dir_info.tracking_info = tracking_info;
          modify_directory_information(new_dir_info, lca, node);
          store_to_current_pointer(request_buffer);
          return;
        }
        else{
          //if dirty, need to write back
          net_cmd_t net_cmd_writeback;
          net_cmd_writeback.src = node;
          net_cmd_writeback.proc_cmd = pc;
          net_cmd_writeback.proc_cmd.busop = WRITEBACK;
          net_cmd_writeback.proc_cmd.permit_tag = EXCLUSIVE;
          // why passing pc? should I not be passing a new command with invalidation?
          for (int i = 0; i < 32; ++i){
            if (check_tracking_info(tracking_info, i)){
              net_cmd_writeback.dest = i;
              if ((net->to_net(node, PRI2, net_cmd_writeback))){
                request_buffer.net_cmd_counter++;
                tracking_info = clear_tracking_info(tracking_info, i); // clearing shared bit one at a time
              } else {
                new_dir_info.control_bits = control_bits;
                store_to_current_pointer(request_buffer);
                new_dir_info.tracking_info = tracking_info;
                modify_directory_information(new_dir_info, lca, node);
                return;
              }
            }
          }
          new_dir_info.control_bits = control_bits;
          store_to_current_pointer(request_buffer);
          new_dir_info.tracking_info = tracking_info;
          modify_directory_information(new_dir_info, lca, node);
          return;
        }
      }
      break;

      //Below comments are old code that should be used with caution
      //inflight is for locking memory until it is guaranteed to have reached the requesting node
      //using a ack from the requesting node

      //check if inflight
      
      //assumes data will always be in local memory to read
      //if cache line is clean 
      //update directory with net_cmd.src as new holder of cache line
      //copy_cache_line(pc.data, mem[lcl]);
      //cache->reply(pc);
      //return(false);
      //else
      //net_cmd_t net_cmd_kill;
      //net_cmd_kill.src = node;
      //net_cmd_kill.proc_cmd = pc;
      //for i in list(cacheLine):
      //  net_cmd_kill.dest = i;
      //  net->to_net(node,PRI2,net_cmd_kill);
      //return;
    }
    case WRITEBACK: {
      copy_cache_line(mem[lcl], pc.data);
      proc_cmd_writeback_p = false;
      return;
      break;
    }
      
    case INVALIDATE:{
      // ***** FYTD *****
      ERROR("Invalidation issued from processor!");
      proc_cmd_p = false;
      return;  // need to return something for now
      break;
    }
    default:{
      // ***** FYTD *****
      ERROR("Invalid bus operation!");
      break;
    }
    }
    
  } else { // global
    ++global_accesses;
    net_cmd_t net_cmd;

    net_cmd.src = node;
    net_cmd.dest = dest;
    net_cmd.proc_cmd = pc;
    //Capacity eviction writeback
    if (pc.busop == WRITEBACK){
      if ((net->to_net(node, PRI0, net_cmd))){
        proc_cmd_writeback_p = false;
      }
    } 
    //PRI3 - Request for data
    else{
      if ((net->to_net(node, PRI3, net_cmd))){
        proc_cmd_p = false;
      }
    }
    return;
  }
  return; // need to return something
}


// receive a net request
void iu_t::process_net_request(net_cmd_t net_cmd) {
  proc_cmd_t pc = net_cmd.proc_cmd;

  int lcl = gen_local_cache_line(pc.addr);
  int src = net_cmd.src;
  int dest = net_cmd.dest;



  // ***** FYTD *****

  switch(pc.busop) {
    case READ: {
      net_cmd.dest = src;
      net_cmd.src = dest;
      directory_information dir_info = get_directory_information(lcl);
      control_bits_p control_bits = dir_info.control_bits;
      dir_mem_buf request_buffer = retrieve_buffer_with_current_pointer();
      int tracking_info = dir_info.tracking_info;
      directory_information new_dir_info;
      //TODO: check if inflight bit (directory) cleared or (securedInflightBit(buffer) && inflight bit set) and not completed
      
      //if inflight bit cleared
      //set inflight bit
      //set buffer securedInflightBit

      if (control_bits.inflight == false) {
        //set inflight bit
        control_bits.inflight = true;
        request_buffer.securedInflightBit = true;
      }
      
      //TODO Check if inlight bit is set and securedInflightBit (directory)
      //Start of big if statement
      if((control_bits.inflight == true) && (request_buffer.securedInflightBit == true)){

        //Check directory for location and that it is not local in-flight
        //Up to date means clean
        //if local_mem clean and read request (permit_tag == SHARED)
        // copy_cache_line(pc.data, mem[lcl]);
        // net_cmd.proc_cmd = pc;
        // if ((net->to_net(node, PRI1, net_cmd))){
        //    update directory including src in one-hot
        //    net_cmd_p = false;
        //    set as no longer inflight
        //    clear securedInflightBit
        //    set as completed
        // }
        // return;
        if (control_bits.dirty == false && pc.permit_tag == SHARED){
          if ((net->to_net(node, PRI1, net_cmd))){
            copy_cache_line(mem[lcl], pc.data);
            tracking_info |= (1 << src);
            control_bits.inflight = false;
            request_buffer.securedInflightBit = false;
            request_buffer.completed = true;
            new_dir_info.control_bits = control_bits;
            new_dir_info.tracking_info = tracking_info;
            store_to_current_pointer(request_buffer);
            modify_directory_information(new_dir_info, lcl, node);
            return;
          } else {
            return;
          }
        }

        //else if local_mem clean and store request (permit_tag == MODIFIED)
        // if (nobody has the cache line or only the dest has the cache line){
        //   copy_cache_line(pc.data, mem[lcl]);
        //   net_cmd.proc_cmd = pc;
        //   if ((net->to_net(node, PRI1, net_cmd))){
        //      update directory current holders and set as dirty
        //      net_cmd_p = false;
        //      set as no longer inflight
        //      clear securedInflightBit
        //      set as completed
        //   }
        // } else {
        //  net_cmd_t net_cmd_inv;
        //  net_cmd_inv.src = node;
        //  net_cmd_inv.proc_cmd = pc;
        //  net_cmd_inv.proc_cmd.busop = INVALIDATE;
        //  net_cmd_inv.proc_cmd.permit_tag = SHARED;
        //  // TODO: check that invalidations are being properly sent out with only one directory access
        //  for (int i = 0; i < 32; ++i){
        //    if (check_tracking_info(lcl, i) && (i != dest)){
        //      net_cmd_inv.dest = i;
        //      if ((net->to_net(node, PRI2, net_cmd_inv))){
        //        net_cmd_counter++;
        //        clear_tracking_info(lcl, i); // clearing shared bit one at a time
        //      } else {
        //        return;
        //      }
        //    }
        //  }
        //  return;
        // }
        else if(control_bits.dirty == false && pc.permit_tag == MODIFIED) {
          if((tracking_info == 0) || (tracking_info == (1 << dest))){
            copy_cache_line(mem[lcl], pc.data);
            if ((net->to_net(node, PRI1, net_cmd))){
              tracking_info |= (1 << node);// current holder?
              control_bits.dirty = true;
              control_bits.inflight = false;
              request_buffer.securedInflightBit = false;
              request_buffer.completed = true;
              new_dir_info.control_bits = control_bits;
              new_dir_info.tracking_info = tracking_info;
              store_to_current_pointer(request_buffer);
              modify_directory_information(new_dir_info, lcl, node);
              return;
            }
            else{
              net_cmd_t net_cmd_inv;
              net_cmd_inv.src = node;
              net_cmd_inv.proc_cmd = pc;
              net_cmd_inv.proc_cmd.busop = INVALIDATE;
              net_cmd_inv.proc_cmd.permit_tag = SHARED;
              for (int i = 0; i < 32; ++i){
                if (check_tracking_info(tracking_info, i) && (i != dest)){
                  net_cmd_inv.dest = i;
                  if ((net->to_net(node, PRI2, net_cmd_inv))){
                    request_buffer.net_cmd_counter++;
                    tracking_info = clear_tracking_info(tracking_info, i); // clearing shared bit one at a time
                  } else {
                    new_dir_info.control_bits = control_bits;
                    new_dir_info.tracking_info = tracking_info;
                    modify_directory_information(new_dir_info, lcl, node);
                    store_to_current_pointer(request_buffer);
                    return;
                  }
                }
              }
              new_dir_info.control_bits = control_bits;
              new_dir_info.tracking_info = tracking_info;
              store_to_current_pointer(request_buffer);
              modify_directory_information(new_dir_info, lcl, node);
              return;
            }
          }
        }

        //else if local_mem dirty
        //else{
        //  //if dirty, need to write back
        //  net_cmd_t net_cmd_writeback;
        //  net_cmd_writeback.src = node;
        //  net_cmd_writeback.proc_cmd = pc;
        //  net_cmd_writeback.proc_cmd.busop = WRITEBACK;
        //  net_cmd_writeback.proc_cmd.permit_tag = EXCLUSIVE;
        //  // why passing pc? should I not be passing a new command with invalidation?
        //  for (int i = 0; i < 32; ++i){
        //    if (check_tracking_info(lcl, i)){
        //      net_cmd_writeback.dest = i;
        //      if ((net->to_net(node, PRI2, net_cmd_writeback))){
        //        net_cmd_counter++;
        //        clear_tracking_info(lcl, i); // clearing shared bit one at a time
        //      } else {
        //        return;
        //      }
        //    }
        //  }
        //  return;
        //}
        else if (control_bits.dirty == true) {
          net_cmd_t net_cmd_writeback;
          net_cmd_writeback.src = node;
          net_cmd_writeback.proc_cmd = pc;
          net_cmd_writeback.proc_cmd.busop = WRITEBACK;
          net_cmd_writeback.proc_cmd.permit_tag = EXCLUSIVE;
          for (int i = 0; i < 32; ++i){
            if (check_tracking_info(tracking_info, i)){
              net_cmd_writeback.dest = i;
              if ((net->to_net(node, PRI2, net_cmd_writeback))){
                request_buffer.net_cmd_counter++;
                tracking_info = clear_tracking_info(tracking_info, i); // clearing shared bit one at a time
              } else {
                new_dir_info.control_bits = control_bits;
                new_dir_info.tracking_info = tracking_info;
                modify_directory_information(new_dir_info, lcl, node);
                store_to_current_pointer(request_buffer);
                return;
              }
            }
          }
          new_dir_info.control_bits = control_bits;
          new_dir_info.tracking_info = tracking_info;
          store_to_current_pointer(request_buffer);
          modify_directory_information(new_dir_info, lcl, node);
          return;
        }
        //Old code below be cautious on use
        // identify current holder of data
        // issue writeback to current holder of data
        // net_cmd_t nc = net_cmd;
        // nc.dest = current holder of data;
        // nc.src = net_cmd.dest;
        // nc.proc_cmd.busop = WRITEBACK;
        // if ((net->to_net(node, PRI1, nc))){
        //    update directory as clean
        //    update directory as inflight
        // }
        //end of big if statement
      } else{
        return;
      }

    }
    case WRITEBACK:{
      response_t r;
      net_cmd_t net_cmd;

      r = cache->snoop(pc);
      net_cmd.proc_cmd = pc;
      
      if (r.hit_p){
        if (proc_cmd_writeback_p){
          if ((net->to_net(node, PRI0, net_cmd))){
            int_net_cmd_p = false;
            proc_cmd_writeback_p = false;
          }
        } else {
          ERROR("Should've been an empty writeback buffer.");
        }
      } else {
        int_net_cmd_p = false;
        proc_cmd_writeback_p = false;
      }
      return;
    }
    case INVALIDATE:{
      response_t r;
      r = cache->snoop(pc);
      // if (r.hit_p){
      //   net_cmd.bus_tag_t = 1;
      // } else {
      //   net_cmd.bus_tag_t = 0;
      // }

      if ((net->to_net(node, PRI0, net_cmd))){
        int_net_cmd_p = false;
      }
      return;
    }
    default:{
      // ***** FYTD *****
      return;  // need to return something for now
    }
  }
}

void iu_t::process_net_reply(net_cmd_t net_cmd) {
  proc_cmd_t pc = net_cmd.proc_cmd;
  int lcl = gen_local_cache_line(pc.addr);

  // ***** FYTD *****
  
  switch(pc.busop) {
  case READ:{ // assume local
    cache->reply(pc);
    // no change to directory infor, so should I still pack it and pass it back?
    return;
  }
      
  case WRITEBACK:{
    directory_information dir_info = get_directory_information(lcl);
    control_bits_p control_bits = dir_info.control_bits;
    dir_mem_buf request_buffer = retrieve_buffer_with_current_pointer();
    directory_information new_dir_info;
    request_buffer.net_cmd_counter--;
    /*
    if net_cmd_counter == 0 and nobody has it or only net_cmd_buf.proc_cmd.src has it
    net_cmd.proc_cmd.permit_tag = net_cmd_buf.proc_cmd.permit_tag;
    //read request originally
    
    if (net_cmd_buf.proc_cmd.permit_tag == SHARED){
      copy_cache_line(mem[lcl], pc.data);
      net_cmd.src = net_cmd_buf.dest;
      net_cmd.dest = net_cmd_buf.src;
      // if ((net->to_net(node, PRI1, net_cmd))){
      //    update directory including src in one-hot
      //    update directory as clean
      //    net_cmd_p = false;
      //    set as no longer inflight
      //    clear securedInflightBit
      //    set as completed
      // }
    } 
    //write request originally
    else{
      net_cmd.src = net_cmd_buf.dest;
      net_cmd.dest = net_cmd_buf.src;
      // if ((net->to_net(node, PRI1, net_cmd))){
      //    copy_cache_line(mem[lcl], pc.data);
      //    update directory including src in one-hot
      //    update directory as dirty
      //    net_cmd_p = false;
      //    set as no longer inflight
      //    clear securedInflightBit
      //    set as completed
      // }
    }
    */
    
    int tracking_info = dir_info.tracking_info;
    if (request_buffer.net_cmd_counter == 0 && ((tracking_info == 0) || (tracking_info == (1 << request_buffer.net_cmd_buf.src)))) {
      net_cmd.proc_cmd.permit_tag = request_buffer.net_cmd_buf.proc_cmd.permit_tag;
    }
    if (request_buffer.net_cmd_buf.proc_cmd.permit_tag == SHARED){
      net_cmd.src = request_buffer.net_cmd_buf.dest;
      net_cmd.dest = request_buffer.net_cmd_buf.src;
      if ((net->to_net(node, PRI1, net_cmd))){
        copy_cache_line(mem[lcl], pc.data);
        //update directory including dest in one-hot (source of message)
        tracking_info |= (1 << net_cmd.dest);
        //update directory as clean
        control_bits.dirty = false;
        //set as no longer inflightre
        control_bits.inflight = false;
        //clear securedInflightBit
        request_buffer.securedInflightBit = false;
        //set as completed
        request_buffer.completed = true;
      }
    }else{
      net_cmd.src = request_buffer.net_cmd_buf.dest;
      net_cmd.dest = request_buffer.net_cmd_buf.src;
      if ((net->to_net(node, PRI1, net_cmd))){
        copy_cache_line(mem[lcl], pc.data);
        //update directory including src in one-hot
        tracking_info |= (1 << net_cmd.dest);
        //update directory as dirty
        control_bits.dirty = true;
        //set as no longer inflight
        control_bits.inflight = false;
        //clear securedInflightBit
        request_buffer.securedInflightBit = false;
        //set as completed
        request_buffer.completed = true;
      }
    }
    new_dir_info.control_bits = control_bits;
    store_to_current_pointer(request_buffer);
    new_dir_info.tracking_info = tracking_info;
    modify_directory_information(new_dir_info, lcl, node);
    return; 
  }

  case INVALIDATE:{
    /*
    if net_cmd_counter == 0 and nobody has it or only net_cmd_buf.proc_cmd.src has it continue
    net_cmd.proc_cmd.permit_tag = net_cmd_buf.proc_cmd.permit_tag;
    //read request originally
    if (net_cmd_buf.proc_cmd.permit_tag == SHARED){
      copy_cache_line(mem[lcl], pc.data);
      net_cmd.src = net_cmd_buf.dest;
      net_cmd.dest = net_cmd_buf.src;
      // if ((net->to_net(node, PRI1, net_cmd))){
      //    update directory including net_cmd_buf.src; in one-hot
      //    update directory as clean
      //    net_cmd_p = false;
      //    set as no longer inflight
      //    clear securedInflightBit
      //    set as completed
      // }
    } 
    //write request originally
    else{
      copy_cache_line(mem[lcl], pc.data);
      net_cmd.src = net_cmd_buf.dest;
      net_cmd.dest = net_cmd_buf.src;
      // if ((net->to_net(node, PRI1, net_cmd))){
      //    update directory including src in one-hot
      //    update directory as dirty
      //    net_cmd_p = false;
      //    set as no longer inflight
      //    clear securedInflightBit
      //    set as completed
      // }
    }
    */
    directory_information dir_info = get_directory_information(lcl);
    control_bits_p control_bits = dir_info.control_bits;
    dir_mem_buf request_buffer = retrieve_buffer_with_current_pointer();
    directory_information new_dir_info;
    request_buffer.net_cmd_counter--;
    int tracking_info = dir_info.tracking_info;
    if (request_buffer.net_cmd_counter == 0 && ((tracking_info == 0) || (tracking_info == (1 << request_buffer.net_cmd_buf.src)))) {
      net_cmd.proc_cmd.permit_tag = request_buffer.net_cmd_buf.proc_cmd.permit_tag;
    }
    if (request_buffer.net_cmd_buf.proc_cmd.permit_tag == SHARED){
      copy_cache_line(mem[lcl], pc.data);
      net_cmd.src = request_buffer.net_cmd_buf.dest;
      net_cmd.dest = request_buffer.net_cmd_buf.src;
      if((net->to_net(node, PRI1, net_cmd))){
        tracking_info |= (1 << net_cmd.dest);
        control_bits.dirty = false;
        control_bits.inflight = false;
        request_buffer.securedInflightBit = false;
        request_buffer.completed = true;
      }
    }else{
      copy_cache_line(mem[lcl], pc.data);
      net_cmd.src = request_buffer.net_cmd_buf.dest;
      net_cmd.dest = request_buffer.net_cmd_buf.src;
      if((net->to_net(node, PRI1, net_cmd))){
        tracking_info |= (1 << net_cmd.dest);
        control_bits.dirty = true;
        control_bits.inflight = false;
        request_buffer.securedInflightBit = false;
        request_buffer.completed = true;
      }
    }
    new_dir_info.control_bits = control_bits;
    store_to_current_pointer(request_buffer);
    new_dir_info.tracking_info = tracking_info;
    modify_directory_information(new_dir_info, lcl, node);
    return;
  }
  default:{
    ERROR("should not reach default");
    return;  // need to return something
  }
  }
}

void iu_t::print_stats() {
  printf("------------------------------\n");
  printf("%d: iu\n", node);
  
  printf("num local  accesses = %d\n", local_accesses);
  printf("num global accesses = %d\n", global_accesses);
}

// dir_mem modification functions
void iu_t::modify_control_bits(control_bits_p controls, int lca) {//need to 
  //modify control bits in dir_mem
  inflight_dirty[lca][0] = controls.inflight;
  inflight_dirty[lca][1] = controls.dirty;
}

control_bits_p iu_t::get_control_bits(int lca) {
  control_bits_p controls;
  controls.inflight = inflight_dirty[lca][0];
  controls.dirty = inflight_dirty[lca][1];
  return controls;
}

void iu_t::store_tracking_info(int lca, int tracking_info) {
  shared_tracking_info[lca] = tracking_info;
}

int iu_t::get_tracking_info(int lca) {
  return shared_tracking_info[lca];
}


void iu_t::store_to_current_pointer(dir_mem_buf request_buffer) {
  dir_mem_buffer[buffer_current_pointer % BUFFER_SIZE][0] = (request_buffer.securedInflightBit == 1);
  dir_mem_buffer[buffer_current_pointer % BUFFER_SIZE][1] = (request_buffer.completed == 1);
  dir_mem_buffer[buffer_current_pointer % BUFFER_SIZE][2] = request_buffer.net_cmd_buf.src;
  dir_mem_buffer[buffer_current_pointer % BUFFER_SIZE][3] = request_buffer.net_cmd_buf.dest;
  dir_mem_buffer[buffer_current_pointer % BUFFER_SIZE][4] = request_buffer.net_cmd_buf.proc_cmd.busop;
  dir_mem_buffer[buffer_current_pointer % BUFFER_SIZE][5] = request_buffer.net_cmd_buf.proc_cmd.addr;
  dir_mem_buffer[buffer_current_pointer % BUFFER_SIZE][6] = request_buffer.net_cmd_buf.proc_cmd.tag;
  dir_mem_buffer[buffer_current_pointer % BUFFER_SIZE][7] = request_buffer.net_cmd_buf.proc_cmd.permit_tag;
  dir_mem_buffer[buffer_current_pointer % BUFFER_SIZE][8] = request_buffer.net_cmd_counter;

}

dir_mem_buf iu_t::retrieve_buffer_with_read_pointer() {
  dir_mem_buf new_request_buffer;
  
  new_request_buffer.securedInflightBit = dir_mem_buffer[buffer_read_pointer % BUFFER_SIZE][0] == 1;
  new_request_buffer.completed = dir_mem_buffer[buffer_read_pointer % BUFFER_SIZE][1] == 1;
  new_request_buffer.net_cmd_buf.src = dir_mem_buffer[buffer_read_pointer % BUFFER_SIZE][2];
  new_request_buffer.net_cmd_buf.dest = dir_mem_buffer[buffer_read_pointer % BUFFER_SIZE][3];
  new_request_buffer.net_cmd_buf.proc_cmd.busop = static_cast<busop_t>(dir_mem_buffer[buffer_read_pointer % BUFFER_SIZE][4]);
  new_request_buffer.net_cmd_buf.proc_cmd.addr = static_cast<address_t>(dir_mem_buffer[buffer_read_pointer % BUFFER_SIZE][5]);
  new_request_buffer.net_cmd_buf.proc_cmd.tag = static_cast<bus_tag_t>(dir_mem_buffer[buffer_read_pointer % BUFFER_SIZE][6]);
  new_request_buffer.net_cmd_buf.proc_cmd.permit_tag = static_cast<permit_tag_t>(dir_mem_buffer[buffer_read_pointer % BUFFER_SIZE][7]);
  new_request_buffer.net_cmd_counter = dir_mem_buffer[buffer_read_pointer % BUFFER_SIZE][8];

  return new_request_buffer;
}

void iu_t::clear_buffer_at_read_pointer(){
  for (int i = 0; i < 8; ++i){
    dir_mem_buffer[buffer_read_pointer % BUFFER_SIZE][i] = 0; // clear the buffer
  }
}

dir_mem_buf iu_t::retrieve_buffer_with_current_pointer() {
  dir_mem_buf new_request_buffer;
  
  new_request_buffer.securedInflightBit = (dir_mem_buffer[buffer_current_pointer % BUFFER_SIZE][0] == 1);
  // new_request_buffer.valid = dir_mem_buffer[buffer_current_pointer % BUFFER_SIZE][1] == 1;
  new_request_buffer.completed = (dir_mem_buffer[buffer_current_pointer % BUFFER_SIZE][1] == 1);
  new_request_buffer.net_cmd_buf.src = dir_mem_buffer[buffer_current_pointer % BUFFER_SIZE][2];
  new_request_buffer.net_cmd_buf.dest = dir_mem_buffer[buffer_current_pointer % BUFFER_SIZE][3];
  new_request_buffer.net_cmd_buf.proc_cmd.busop = static_cast<busop_t>(dir_mem_buffer[buffer_current_pointer % BUFFER_SIZE][4]);
  new_request_buffer.net_cmd_buf.proc_cmd.addr = static_cast<address_t>(dir_mem_buffer[buffer_current_pointer % BUFFER_SIZE][5]);
  new_request_buffer.net_cmd_buf.proc_cmd.tag = static_cast<address_t>(dir_mem_buffer[buffer_current_pointer % BUFFER_SIZE][6]);
  new_request_buffer.net_cmd_buf.proc_cmd.permit_tag = static_cast<permit_tag_t>(dir_mem_buffer[buffer_current_pointer % BUFFER_SIZE][7]);
  new_request_buffer.net_cmd_counter = dir_mem_buffer[buffer_current_pointer % BUFFER_SIZE][8];
  return new_request_buffer;
}

void iu_t::modify_directory_information(directory_information dir_info, int lca, int src) {
  store_tracking_info(lca, dir_info.tracking_info);
  modify_control_bits(dir_info.control_bits, lca);
}

directory_information iu_t::get_directory_information(int lca) {
  directory_information dir_info;
  dir_info.control_bits = get_control_bits(lca);
  dir_info.tracking_info = get_tracking_info(lca);
  return dir_info;
}

int iu_t::set_tracking_info(int tracking_info, int src) {
  return tracking_info | (1 << src);
}

bool iu_t::check_tracking_info(int tracking_info, int src) {
  return (tracking_info & (1 << src)) != 0;
}

int iu_t::clear_tracking_info(int tracking_info, int src) {
  tracking_info &= ~(1 << src);
  return tracking_info;
}