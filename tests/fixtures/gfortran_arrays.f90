PROGRAM ARRAYS_EXT
  INTEGER A(4), B(4), AV, AL
  LOGICAL L(4)
  INTEGER M1(2,2), M2(2,2), MT(2,2), MM(2,2)
  DATA A /1, 2, 3, 4/
  DATA B /4*2/
  DATA L /.TRUE., .FALSE., .TRUE., .TRUE./
  M1(1,1) = 1
  M1(1,2) = 2
  M1(2,1) = 3
  M1(2,2) = 4
  M2(1,1) = 5
  M2(1,2) = 6
  M2(2,1) = 7
  M2(2,2) = 8
  MT = TRANSPOSE(M1)
  MM = MATMUL(M1, M2)
  AV = 0
  AL = 0
  IF (ANY(L)) AV = 1
  IF (ALL(L)) AL = 1
  WRITE(*, '(5I6)') SUM(A), PRODUCT(A), MINVAL(A), MAXVAL(A), DOT_PRODUCT(A, B)
  WRITE(*, '(3I6)') COUNT(L), AV, AL
  WRITE(*, '(3I6)') MT(1,2), MM(1,1), MM(2,2)
END PROGRAM ARRAYS_EXT
