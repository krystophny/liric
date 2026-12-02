declare i8 @llvm.fshl.i8(i8, i8, i8)
declare i8 @llvm.fshr.i8(i8, i8, i8)
declare i16 @llvm.fshl.i16(i16, i16, i16)
declare i16 @llvm.fshr.i16(i16, i16, i16)
declare i32 @llvm.fshl.i32(i32, i32, i32)
declare i32 @llvm.fshr.i32(i32, i32, i32)
declare i64 @llvm.fshl.i64(i64, i64, i64)
declare i64 @llvm.fshr.i64(i64, i64, i64)

; Exit code 0 when every funnel shift matches LLVM semantics, else the
; number of the last failing case.
define i32 @main() {
entry:
  %v1 = call i8 @llvm.fshl.i8(i8 90, i8 -61, i8 0)
  %c1 = icmp eq i8 %v1, 90
  %r1 = select i1 %c1, i32 0, i32 1
  %v2 = call i8 @llvm.fshr.i8(i8 90, i8 -61, i8 0)
  %c2 = icmp eq i8 %v2, -61
  %r2 = select i1 %c2, i32 %r1, i32 2
  %v3 = call i8 @llvm.fshl.i8(i8 90, i8 -61, i8 3)
  %c3 = icmp eq i8 %v3, -42
  %r3 = select i1 %c3, i32 %r2, i32 3
  %v4 = call i8 @llvm.fshr.i8(i8 90, i8 -61, i8 3)
  %c4 = icmp eq i8 %v4, 88
  %r4 = select i1 %c4, i32 %r3, i32 4
  %v5 = call i8 @llvm.fshl.i8(i8 90, i8 -61, i8 11)
  %c5 = icmp eq i8 %v5, -42
  %r5 = select i1 %c5, i32 %r4, i32 5
  %v6 = call i8 @llvm.fshr.i8(i8 90, i8 -61, i8 11)
  %c6 = icmp eq i8 %v6, 88
  %r6 = select i1 %c6, i32 %r5, i32 6
  %v7 = call i16 @llvm.fshl.i16(i16 4660, i16 -21555, i16 0)
  %c7 = icmp eq i16 %v7, 4660
  %r7 = select i1 %c7, i32 %r6, i32 7
  %v8 = call i16 @llvm.fshr.i16(i16 4660, i16 -21555, i16 0)
  %c8 = icmp eq i16 %v8, -21555
  %r8 = select i1 %c8, i32 %r7, i32 8
  %v9 = call i16 @llvm.fshl.i16(i16 4660, i16 -21555, i16 3)
  %c9 = icmp eq i16 %v9, -28251
  %r9 = select i1 %c9, i32 %r8, i32 9
  %v10 = call i16 @llvm.fshr.i16(i16 4660, i16 -21555, i16 3)
  %c10 = icmp eq i16 %v10, -27271
  %r10 = select i1 %c10, i32 %r9, i32 10
  %v11 = call i16 @llvm.fshl.i16(i16 4660, i16 -21555, i16 19)
  %c11 = icmp eq i16 %v11, -28251
  %r11 = select i1 %c11, i32 %r10, i32 11
  %v12 = call i16 @llvm.fshr.i16(i16 4660, i16 -21555, i16 19)
  %c12 = icmp eq i16 %v12, -27271
  %r12 = select i1 %c12, i32 %r11, i32 12
  %v13 = call i32 @llvm.fshl.i32(i32 305419896, i32 -1698898192, i32 0)
  %c13 = icmp eq i32 %v13, 305419896
  %r13 = select i1 %c13, i32 %r12, i32 13
  %v14 = call i32 @llvm.fshr.i32(i32 305419896, i32 -1698898192, i32 0)
  %c14 = icmp eq i32 %v14, -1698898192
  %r14 = select i1 %c14, i32 %r13, i32 14
  %v15 = call i32 @llvm.fshl.i32(i32 305419896, i32 -1698898192, i32 3)
  %c15 = icmp eq i32 %v15, -1851608124
  %r15 = select i1 %c15, i32 %r14, i32 15
  %v16 = call i32 @llvm.fshr.i32(i32 305419896, i32 -1698898192, i32 3)
  %c16 = icmp eq i32 %v16, 324508638
  %r16 = select i1 %c16, i32 %r15, i32 16
  %v17 = call i32 @llvm.fshl.i32(i32 305419896, i32 -1698898192, i32 35)
  %c17 = icmp eq i32 %v17, -1851608124
  %r17 = select i1 %c17, i32 %r16, i32 17
  %v18 = call i32 @llvm.fshr.i32(i32 305419896, i32 -1698898192, i32 35)
  %c18 = icmp eq i32 %v18, 324508638
  %r18 = select i1 %c18, i32 %r17, i32 18
  %v19 = call i64 @llvm.fshl.i64(i64 81985529216486895, i64 -81985529216486896, i64 0)
  %c19 = icmp eq i64 %v19, 81985529216486895
  %r19 = select i1 %c19, i32 %r18, i32 19
  %v20 = call i64 @llvm.fshr.i64(i64 81985529216486895, i64 -81985529216486896, i64 0)
  %c20 = icmp eq i64 %v20, -81985529216486896
  %r20 = select i1 %c20, i32 %r19, i32 20
  %v21 = call i64 @llvm.fshl.i64(i64 81985529216486895, i64 -81985529216486896, i64 3)
  %c21 = icmp eq i64 %v21, 655884233731895167
  %r21 = select i1 %c21, i32 %r20, i32 21
  %v22 = call i64 @llvm.fshr.i64(i64 81985529216486895, i64 -81985529216486896, i64 3)
  %c22 = icmp eq i64 %v22, -10248191152060862
  %r22 = select i1 %c22, i32 %r21, i32 22
  %v23 = call i64 @llvm.fshl.i64(i64 81985529216486895, i64 -81985529216486896, i64 67)
  %c23 = icmp eq i64 %v23, 655884233731895167
  %r23 = select i1 %c23, i32 %r22, i32 23
  %v24 = call i64 @llvm.fshr.i64(i64 81985529216486895, i64 -81985529216486896, i64 67)
  %c24 = icmp eq i64 %v24, -10248191152060862
  %r24 = select i1 %c24, i32 %r23, i32 24
  ret i32 %r24
}
