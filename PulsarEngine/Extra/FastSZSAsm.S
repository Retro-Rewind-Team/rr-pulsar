# DecodeSZS logic developed by Rambo.

.text
.global decodeSZSAsm
.align 0x20
decodeSZSAsm:
    lwz r5, 4(r4)
    li r11, 0x20
    li r6, 0
    mr r0, r5
    addi r4, r4, 0xF
    addi r3, r3, -1
    cmpwi r5, 0x132
    ble decode_small_block_loop
    addi r5, r5, -0x132
    nop # Align
    nop
    nop
    nop
    nop
    nop
    nop
decode_main_loop:
    srwi. r6, r6, 1
    bne fetch_bit_byte_main
    lbzu r7, 1(r4)
    li r6, 0x80
fetch_bit_byte_main:
    and. r8, r6, r7
    lbzu r8, 1(r4)
    beq decode_repeat_sequence_main
    andi. r9, r3, 0x1F
    bne emit_literal_and_continue_main
    dcbz r11, r3
emit_literal_and_continue_main:
    addic.    r5, r5, -1
    stbu      r8, 1(r3)
    bne       decode_main_loop
    b         check_block_reset_main
decode_repeat_sequence_main:
    lbzu    r9, 1(r4)
    srwi.   r10, r8, 4
    bne     prepare_copy_main
    lbzu    r10, 1(r4)
    addi    r10, r10, 0x10
prepare_copy_main:
    addi    r10, r10, 2
    insrwi  r9, r8, 4, 20
    subf    r5, r10, r5
    subf    r8, r9, r3
    mtctr   r10
    addi    r8, r8, 1
copy_repeated_bytes_main:
    andi.   r9, r3, 0x1F
    lbz     r9, -1(r8)
    addi    r8, r8, 1
    bne     copy_repeated_bytes_main_continue
    dcbz    r11, r3
copy_repeated_bytes_main_continue:
    stbu    r9, 1(r3)
    bdnz    copy_repeated_bytes_main
    cmpwi   r5, 0
    bgt     decode_main_loop
check_block_reset_main:
    addi    r5, r5, 0x132
    cmpwi   r5, 0
    ble     return_decompressed_size
decode_small_block_loop:
    srwi.   r6, r6, 1
    bne     fetch_bit_byte_small
    lbzu    r7, 1(r4)
    li      r6, 0x80
fetch_bit_byte_small:
    and.    r8, r6, r7
    lbzu    r8, 1(r4)
    beq     decode_repeat_sequence_small
    addic.  r5, r5, -1
    stbu    r8, 1(r3)
    bne     decode_small_block_loop
    b       return_decompressed_size
decode_repeat_sequence_small:
    lbzu    r9, 1(r4)
    srwi.   r10, r8, 4
    bne     prepare_copy_small
    lbzu    r10, 1(r4)
    addi    r10, r10, 0x10
prepare_copy_small:
    addi    r10, r10, 2
    insrwi  r9, r8, 4, 20
    subf.   r5, r10, r5
    blt     return_decompressed_size
    subf    r8, r9, r3
    mtctr   r10
    addi    r8, r8, 1
copy_repeated_bytes_small:
    lbz     r9, -1(r8)
    addi    r8, r8, 1
    stbu    r9, 1(r3)
    bdnz    copy_repeated_bytes_small
    cmpwi   r5, 0
    bgt     decode_small_block_loop
return_decompressed_size:
    mr      r3, r0
    blr

# Based on the original FastSZS by Rambo.
.global decodeSZSCheckedAsm
.align 0x20
decodeSZSCheckedAsm:
    cmplwi r5, 0x10
    ble checked_error
    cmpwi r6, 0
    ble checked_error
    lwz r9, 4(r4)
    cmplw r9, r6
    bne checked_error
    add r5, r4, r5
    cmplw r5, r4
    ble checked_error
    addi r4, r4, 0x10
    mr r11, r3
    li r7, 0

checked_next:
    cmplw r4, r5
    bge checked_error
    srwi. r7, r7, 1
    bne checked_token
    lbz r8, 0(r4)
    addi r4, r4, 1
    cmplw r4, r5
    bge checked_error
    li r7, 0x80
    cmplwi r8, 0xff
    bne checked_token
    cmplwi r6, 8
    blt checked_token
    subf r0, r4, r5
    cmplwi r0, 8
    blt checked_error
    lwz r9, 0(r4)
    lwz r10, 4(r4)
    stw r9, 0(r3)
    stw r10, 4(r3)
    addi r3, r3, 8
    addi r4, r4, 8
    li r7, 0
    addic. r6, r6, -8
    bne checked_next
    b checked_done

checked_token:
    and. r0, r8, r7
    lbz r9, 0(r4)
    addi r4, r4, 1
    beq checked_repeat
    stb r9, 0(r3)
    addi r3, r3, 1
    addic. r6, r6, -1
    bne checked_next
    b checked_done

checked_repeat:
    cmplw r4, r5
    bge checked_error
    lbz r12, 0(r4)
    addi r4, r4, 1
    srwi. r10, r9, 4
    insrwi r12, r9, 4, 20
    bne checked_length
    cmplw r4, r5
    bge checked_error
    lbz r10, 0(r4)
    addi r4, r4, 1
    addi r10, r10, 0x10
checked_length:
    addi r10, r10, 2
    subf. r6, r10, r6
    blt checked_error
    addi r12, r12, 1
    subf r9, r11, r3
    cmplw r12, r9
    bgt checked_error
    subf r9, r12, r3

    cmplwi r12, 4
    blt checked_bytes
    srwi. r12, r10, 2
    beq checked_bytes
    mtctr r12
checked_copy_words:
    lwz r0, 0(r9)
    addi r9, r9, 4
    stw r0, 0(r3)
    addi r3, r3, 4
    bdnz checked_copy_words
    andi. r10, r10, 3
    beq checked_copied
checked_bytes:
    mtctr r10
checked_copy_bytes:
    lbz r0, 0(r9)
    addi r9, r9, 1
    stb r0, 0(r3)
    addi r3, r3, 1
    bdnz checked_copy_bytes
checked_copied:
    cmpwi r6, 0
    bne checked_next
checked_done:
    subf r3, r11, r3
    blr
checked_error:
    li r3, 0
    blr
