// cache.c
//   by Derek Chiou
//      Oct. 8, 2023
// 

// for 382N-10

// STUDENTS: YOU ARE EXPECTED TO MODIFY THIS FILE.
#include<iostream>
#include <stdio.h>
#include "types.h"
#include "cache.h"
#include "iu.h"
#include "helpers.h"

// ***** FYTD ***** 
response_t cache_t::snoop(proc_cmd_t proc_cmd) {
  response_t r;
  r.hit_p = false;
  r.retry_p = false;
  cache_access_response_t car;
  switch(proc_cmd.busop) {
    case INVALIDATE:
      if(cache_access(proc_cmd.addr, proc_cmd.permit_tag, &car)){
        modify_permit_tag(car, INVALID);
        r.hit_p = true;
      } else{
        r.hit_p = false;
      }
      break;
    case WRITEBACK:
      if(cache_access(proc_cmd.addr, proc_cmd.permit_tag, &car)){
        modify_permit_tag(car, INVALID);
        r.hit_p = true;
        proc_cmd_t wb;
        wb.busop = WRITEBACK;
        address_t address = (car.address_tag << address_tag_shift) + ((car.set & set_mask) << set_shift);
        wb.addr = address; // need a value for now
        copy_cache_line(wb.data, tags[car.set][car.way].data);
        if (iu->from_proc_writeback(wb)) {
          ERROR("should not retry a from_proc_writeback since the writeback buffer should be cleared");
        }
      }
      break;
    default:
      break;
  }
  return(r);
}


// ***** STUDENTS: You can change writeback logic if you really need, but should be OK with the existing implementation. ***** 
void cache_t::reply(proc_cmd_t proc_cmd) {
  // fill cache.  Since processor retries until load/store completes, only need to fill cache.

  cache_access_response_t car = lru_replacement(proc_cmd.addr);

  if (tags[car.set][car.way].permit_tag == MODIFIED) { // need to writeback since replacing modified line
    proc_cmd_t wb;
    wb.busop = WRITEBACK;
    // ***** FYTD: calculate the correct writeback address ***** 
    address_t address = (car.address_tag << address_tag_shift) + ((car.set & set_mask) << set_shift);
    // std::cout << "Tag: " << car.address_tag << std::endl;
    // std::cout << "Set: " << car.set << std::endl;
    // std::cout << "Address: " << address << std::endl;
    wb.addr = address; // need a value for now
    copy_cache_line(wb.data, tags[car.set][car.way].data);
    //if writeback buffer is full, youre screwed
    if (iu->from_proc_writeback(wb)) {
      ERROR("should not retry a from_proc_writeback since there should only be one outstanding request");
    }
  }

  NOTE_ARGS(("%d: replacing addr_tag %d into set %d, assoc %d", node, car.address_tag, car.set, car.way));
  
  car.permit_tag = proc_cmd.permit_tag;
  cache_fill(car, proc_cmd.data);
}

