PROGRAM ARRAYS_EXT
  INTEGER A(4), B(4), X, Y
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
  PRINT '(5I5)', SUM(A), PRODUCT(A), MINVAL(A), MAXVAL(A), DOT_PRODUCT(A, B)
  X = 0
  Y = 0
  IF (ANY(L)) X = 1
  IF (ALL(L)) Y = 1
  PRINT '(3I5)', COUNT(L), X, Y
  PRINT '(3I5)', MT(1,2), MM(1,1), MM(2,2)
END PROGRAM ARRAYS_EXT
