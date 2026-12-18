# Window fields: input, output, output end, zero-fill threshold, input limit.
# r3/r4 are cursors, r5/r25 guard the output and input tails.
# r23 holds the next group handler. r28 tracks cache line allocation.
.text
.align 0x20
.global WiiSZSWindow
WiiSZSWindow:
    stwu r1,-96(r1)
    mflr r0
    stw r0,92(r1)
    stmw r14,8(r1)
    mr r31,r3
    lwz r4,4(r31)
    lwz r30,8(r31)
    lwz r28,12(r31)
    lwz r25,16(r31)
    lwz r3,0(r31)
    addi r5,r30,-4096
    lis r29,WiiSZSWindow_mask@ha
    addi r29,r29,WiiSZSWindow_mask@l
    li r24,32
    li r26,64
    li r27,96
    cmplw r4,r5
    bge- .Ldone
    lbz r6,0(r3)
    slwi r6,r6,2
    lwzx r23,r6,r29
    cmpwi r28,0
    beq- .Lstart
    cmplw r4,r28
    mtctr r23
    bltctr+
.Lroll:
    cmplw r4,r5
    bge- .Ldone
    addi r28,r28,1536
    cmplw r4,r28
    li r0,8
    ble+ .LfillNext
.Lstart:
    li r0,20
    mr r28,r4
.LfillNext:
    mtctr r0
.Lzero:
    dcbz r24,r28
    dcbz r26,r28
    dcbz r27,r28
    addi r28,r28,128
    dcbz 0,r28
    bdnz .Lzero
    clrrwi r28,r28,5
    mtctr r23
    addi r28,r28,-1536
    bctr

# Split each flag into runs of literals separated by matches. n0..n4 are
# the lengths, p0..p4 their input offsets and g0..g4 their first registers.
.macro layout mask,width
    .set bit,1<<(\width-1)
    .set matches,\width
    .set pos,1
    .set slot,14
    .irp i,0,1,2,3,4
        .set n\i,0
        .set p\i,pos
        .set g\i,slot
        .rept \width
            .if \mask & bit
                .set n\i,n\i+1
                .set bit,bit>>1
            .endif
        .endr
        .set bit,bit>>1
        .set matches,matches-n\i
        .if matches == \i
            .set suffix,n\i
        .endif
        .set pos,pos+n\i+2
        .set slot,slot+((n\i+3)>>2)
    .endr
    .set advance,1+\width+matches
.endm

# Use a word for three literals. The guarded middle allows one extra byte.
.macro literals i,store=0,offset=0
    .irp part,0,1
        .set left,n\i-4*\part
        .set reg,g\i+\part
        .if left > 0
            .if \store
                .set at,\offset+4*\part
                .if left == 1
                    stb reg,at(r4)
                .elseif left == 2
                    sth reg,at(r4)
                .else
                    stw reg,at(r4)
                .endif
            .else
                .set at,p\i+4*\part
                .if left == 1
                    lbz reg,at(r3)
                .elseif left == 2
                    lhz reg,at(r3)
                .else
                    lwz reg,at(r3)
                .endif
            .endif
        .endif
    .endr
.endm

# Load match pairs first. Extended matches shift the remaining operands
# by a byte, so the repair path reloads only the runs after that match.
.macro preload start
    .if !high
        lbz r22,advance(r3)
    .elseif !repair
        addi r23,r29,1024
    .endif
    .irp j,0,1,2,3
        .if (\start <= \j) && (\j < matches)
            lhz 18+\j,p\j+n\j(r3)
            .if !high && !repair && (\j == 0)
                slwi r6,r22,2
            .endif
        .endif
    .endr
    .irp j,0,1,2,3,4
        .if matches && (\start <= \j) && (\j <= matches)
            literals \j
        .endif
    .endr
    .if !matches
        lwz r14,1(r3)
        .if !high
            slwi r6,r22,2
        .endif
        .if n0 == 8
            lwz r15,5(r3)
        .endif
    .endif
    .if !high
        .if repair
            slwi r6,r22,2
        .endif
        lwzx r23,r6,r29
    .elseif !repair
        lwzx r23,r6,r23
    .endif
.endm

# Eight-byte speculative copy, with overlap and long matches out of line.
.macro match tag,i
    .if repair
fix\tag\i:
        addi r10,r10,n\i-1
        addi r11,r4,n\i
        li r12,p\i+n\i+2
        bl .Lcopy
        cmpwi r9,16
        blt+ ready\tag\i
        preload \i+1
ready\tag\i:
        mtctr r23
        b after\tag\i
    .else
        clrlwi r8,18+\i,20
        addi r7,18+\i,-4096
        subf r10,r8,r4
        literals \i,1
        cmplwi cr1,r8,7
        lwz r11,n\i-1(r10)
        cmplwi r7,24575
        lwz r12,n\i+3(r10)
        srwi r9,18+\i,12
        .if \i == 0
            mtctr r23
        .endif
        stw r11,n\i(r4)
        stw r12,n\i+4(r4)
        blt- cr1,fix\tag\i
        bgt- fix\tag\i
after\tag\i:
        add r4,r4,r9
        .if matches == \i+1
            addi r4,r4,n\i+2+suffix
        .else
            addi r4,r4,n\i+2
        .endif
    .endif
.endm

.macro group tag,mask,width,first
    .set high,\first
    layout \mask,\width
    .if !repair
\tag:
        preload 0
    .endif
    .irp k,0,1,2,3,4
        .if \k < matches
            match \tag,\k
        .elseif !repair && (\k == matches)
            addi r3,r3,advance-high
            .if matches
                literals \k,1,-suffix
            .else
                mtctr r23
                literals 0,1
                addi r4,r4,n0
            .endif
        .endif
    .endr
    .if !repair
        .if !high
            cmplw cr1,r3,r25
            cmplw r4,r28
            bge- cr1,.Ldone
            bge- .Lroll
        .endif
        bctr
    .endif
.endm

# Common flags dispatch once. The rest use two four-token handlers.
# Emit all fast paths first to keep the repairs out of the hot loop.
.irp pass,0,1
    .set repair,\pass
    .irp flag,FF,F7,EF,FB,DF,FD,BF,7F,FE,7B,DE,BD,BE,7D,77,EE,DD,BB,7E
        group byte\flag,0x\flag,8,0
    .endr
    .irp nibble,0,1,2,3,4,5,6,7,8,9,A,B,C,D,E,F
        group hi\nibble,0x\nibble,4,1
        group lo\nibble,0x\nibble,4,0
    .endr
.endr

.macro copy8 offset
    lwz r0,\offset(r10)
    lwz r12,\offset+4(r10)
    stw r0,\offset(r11)
    stw r12,\offset+4(r11)
.endm

.Lcopy:
    cmpwi r9,0
    bne+ .Lknown
    lbzx r9,r3,r12
    addi r3,r3,1
    addi r9,r9,16
.Lknown:
    addi r7,r9,2
    cmplwi r8,7
    blt- .LshortDist
    addi r10,r10,8
    addi r11,r11,8
    addi r7,r7,-8
    cmpwi r7,8
    bgt- .Llong
    copy8 0
    blr
.LshortDist:
    cmplwi r8,3
    blt- .Lsmall
    b .Lwords
.Llong:
    cmplwi r8,15
    blt- .Lwords
    cmpwi r7,16
    ble+ .Lmedium
.Lwide:
    copy8 0
    copy8 8
    addi r7,r7,-16
    addi r10,r10,16
    cmpwi r7,16
    addi r11,r11,16
    bgt+ .Lwide
.Lmedium:
    copy8 0
    copy8 8
    blr
.Lwords:
    addi r7,r7,3
    srwi r7,r7,2
    mtctr r7
.Lword:
    lwz r0,0(r10)
    addi r10,r10,4
    stw r0,0(r11)
    addi r11,r11,4
    bdnz .Lword
    blr
.Lsmall:
    cmpwi r8,0
    bne- .Lbytes
    lbz r0,0(r10)
    addi r7,r7,15
    srwi r7,r7,4
    rlwimi r0,r0,8,16,23
    mtctr r7
    rlwimi r0,r0,16,0,15
.Lfill:
    stw r0,0(r11)
    stw r0,4(r11)
    stw r0,8(r11)
    stw r0,12(r11)
    addi r11,r11,16
    bdnz .Lfill
    blr
.Lbytes:
    mtctr r7
.Lbyte:
    lbz r0,0(r10)
    addi r10,r10,1
    stb r0,0(r11)
    addi r11,r11,1
    bdnz .Lbyte
    blr
.Ldone:
    stw r3,0(r31)
    stw r4,4(r31)
    stw r28,12(r31)
    lwz r0,92(r1)
    lmw r14,8(r1)
    mtlr r0
    addi r1,r1,96
    blr

.align 0x20
# Flag dispatch, followed by low-nibble continuations.
.global WiiSZSWindow_mask
WiiSZSWindow_mask:
.irp upper,0,1,2,3,4,5,6,7,8,9,A,B,C,D,E,F
    .irp lower,0,1,2,3,4,5,6,7,8,9,A,B,C,D,E,F
        .ifdef byte\upper\lower
            .long byte\upper\lower
        .else
            .long hi\upper
        .endif
    .endr
.endr
.rept 16
    .long lo0,lo1,lo2,lo3,lo4,lo5,lo6,lo7,lo8,lo9,loA,loB,loC,loD,loE,loF
.endr

# Reject an active locked cache, pending DMA or a conflicting DBAT3.
.global WiiSZSBusy
WiiSZSBusy:
    mfspr r3,920
    mfspr r4,542
    lis r5,0x1f00
    and. r3,r3,r5
    bne WiiSZSReturn
    andi. r3,r4,3
    beq WiiSZSReturn
    srwi r4,r4,16
    xori r3,r4,0xe000
WiiSZSReturn:
    blr
.global WiiSZSSync
WiiSZSSync:
    mfspr r3,920
    andis. r3,r3,0x0f00
    bne WiiSZSSync
    sync
    blr
