-- Angle in radians. A numeric return value is passed back to C++.
function heading(seconds)
    return seconds * 0.68 + math.sin(seconds * 1.7) * 0.13
end
function restart()
    EGE.post(1100, 'arrive')
end
