{$MODE OBJFPC}
{$H-}
program freepascal_routines;

function clamp(value, lower, upper: integer): integer;
begin
  if value < lower then
    clamp := lower
  else if value > upper then
    clamp := upper
  else
    clamp := value;
end;

procedure accumulate(var target: integer; amount: integer = 2);
begin
  target := target + amount;
end;

var
  total: integer;

begin
  total := clamp(8, 1, 7);
  accumulate(total);
  writeln(total);
end.
