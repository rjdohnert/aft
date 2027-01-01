{$MODE OBJFPC}
{$H-}
program freepascal_milestone;

type
  TDay = (Mon, Tue, Wed);
  TMask = set of 0..7;
  TWideMask = set of -2..129;
  TPoint = record
    x, y: integer;
  end;

var
  values: array[2..3, 1..2] of integer;
  point: TPoint;
  day: TDay;
  mask: TMask;
  wide: TWideMask;
  combined: TWideMask;
  extra: TWideMask;
  expected: TWideMask;
  filtered: integer;
  i: integer;

function factorial(n: integer): integer;
begin
  if n <= 1 then factorial := 1
  else factorial := n * factorial(n - 1);
end;

function with_default(value: integer; amount: integer = 3): integer;
begin
  with_default := value + amount;
end;

begin
  values[2, 1] := 5;
  point.x := factorial(5);
  day := Tue;
  mask := [0, 2..4];
  wide := [-2, 64, 129];
  filtered := 0;
  i := 0;
  while i < 5 do
  begin
    i := i + 1;
    if i = 2 then continue;
    if i = 5 then break;
    if i in mask then filtered := filtered + i;
  end;
  case day of
    Mon: point.y := 0;
    Tue: point.y := values[2, 1] + 3;
  end;
  writeln(point.x);
  writeln(point.y);
  writeln(filtered);
  if (-2 in wide) and (129 in wide) and (64 in wide) then
    writeln(with_default(4));
  extra := [64];
  combined := wide + extra;
  expected := [-2, 64, 129];
  if combined = expected then writeln(1) else writeln(0);
end.
