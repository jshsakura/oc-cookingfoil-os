"""Draws the interface icons as alpha images: python3 tools/icons.py > ui/assets/icons.c (and ui/assets/icons.bin)"""
import io, cairosvg
from pathlib import Path
from PIL import Image

P = {
 'home': '<path d="M3 11l9-7 9 7v9a1 1 0 0 1-1 1h-5v-6h-6v6H4a1 1 0 0 1-1-1z"/>',
 'grid': '<rect x="3" y="3" width="7" height="7" rx="1.5"/><rect x="14" y="3" width="7" height="7" rx="1.5"/><rect x="3" y="14" width="7" height="7" rx="1.5"/><rect x="14" y="14" width="7" height="7" rx="1.5"/>',
 'down': '<path d="M12 3v12M7 10l5 5 5-5M4 20h16"/>',
 'check': '<path d="M5 12.5l4.5 4.5L19 7.5"/>',
 'back': '<path d="M15 18l-6-6 6-6"/>',
 'next': '<path d="M9 18l6-6-6-6"/>',
 'slide': '<path d="M4 21v-7M4 10V3M12 21v-9M12 8V3M20 21v-5M20 12V3M1 14h6M9 8h6M17 16h6"/>',
 'save': '<path d="M5 3h11l5 5v11a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2zM7 3v5h8V3M7 21v-7h10v7"/>',
 'wifi': '<path d="M2 9a15 15 0 0 1 20 0M5 13a10 10 0 0 1 14 0M8.5 16.5a5 5 0 0 1 7 0M12 20h.01"/>',
 'signal': '<path d="M2 9a15 15 0 0 1 20 0M5 13a10 10 0 0 1 14 0M8.5 16.5a5 5 0 0 1 7 0M12 20h.01"/>',
 'bolt': '<path d="M13 2L4 14h7l-1 8 9-12h-7z"/>',
 'power': '<path d="M12 3v9M6.5 7a8 8 0 1 0 11 0"/>',
 'store': '<rect x="3" y="3" width="7" height="7" rx="1.5"/><rect x="14" y="3" width="7" height="7" rx="1.5"/><rect x="3" y="14" width="7" height="7" rx="1.5"/><rect x="14" y="14" width="7" height="7" rx="1.5"/>',
 'shop': '<path d="M5 8h14l1 12.500H4zM8.500 10.500V7a3.500 3.500 0 0 1 7 0v3.500"/>',
 'net': '<path d="M2 9a15 15 0 0 1 20 0M5 13a10 10 0 0 1 14 0M8.5 16.5a5 5 0 0 1 7 0M12 20h.01"/>',
 'paint': '<path d="M12 3a9 9 0 1 0 0 18c1.4 0 2-.9 2-2 0-1.4 1-2 2-2h2a3 3 0 0 0 3-3c0-6-4-11-9-11z"/><path d="M7.5 12h.01M10 7.5h.01M15 7.5h.01"/>',
 'sun': '<circle cx="12" cy="12" r="4"/><path d="M12 2v2M12 20v2M2 12h2M20 12h2M4.9 4.9l1.4 1.4M17.7 17.7l1.4 1.4M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4"/>',
 'clock': '<circle cx="12" cy="12" r="9"/><path d="M12 7v5l3 2"/>',
 'games': '<rect x="2" y="7" width="20" height="10" rx="5"/><path d="M7 10v4M5 12h4M15.5 12h.01M18.5 12h.01"/>',
 'pad': '<rect x="2" y="7" width="20" height="10" rx="5"/><path d="M7 10v4M5 12h4M15.5 12h.01M18.5 12h.01"/>',
 'sound': '<path d="M4 9h3l5-4v14l-5-4H4zM16 9a4 4 0 0 1 0 6M18.5 6.5a8 8 0 0 1 0 11"/>',
 'link': '<path d="M10 14a4 4 0 0 0 5.7 0l3-3a4 4 0 0 0-5.7-5.7l-1 1M14 10a4 4 0 0 0-5.7 0l-3 3a4 4 0 0 0 5.7 5.7l1-1"/>',
 'box': '<path d="M3 7l9-4 9 4v10l-9 4-9-4zM3 7l9 4 9-4M12 11v10"/>',
 'aim': '<circle cx="12" cy="12" r="7"/><circle cx="12" cy="12" r="2"/><path d="M12 1v4M12 19v4M1 12h4M19 12h4"/>',
 'spin': '<rect x="8" y="6" width="8" height="12" rx="2" transform="rotate(-45 12 12)"/><path d="M15 2.6a9.800 9.800 0 0 1 6.400 6.400M21.900 4.900l-.5 4.100-4-.9M9 21.400a9.800 9.800 0 0 1-6.400-6.400M2.100 19.100l.5-4.100 4 .9"/>',
 'blue': '<path d="M6.500 7.500l11 9-5.500 4.500V3l5.500 4.500-11 9"/>',
 'info': '<circle cx="12" cy="12" r="9"/><path d="M12 11v6M12 7.5h.01"/>',
 'move': '<path d="M12 3v18M3 12h18M9 6l3-3 3 3M9 18l3 3 3-3M6 9l-3 3 3 3M18 9l3 3-3 3"/>',
 'size': '<path d="M5 5l14 14M5 11V5h6M19 13v6h-6"/>',
 'large': '<path d="M4 9V4h5M15 4h5v5M20 15v5h-5M9 20H4v-5"/>',
 'media': '<path d="M9 18V6l11-2v12"/><circle cx="6.500" cy="18" r="2.500"/><circle cx="17.500" cy="16" r="2.500"/>',
 'music': '<path d="M9 18V6l11-2v12"/><circle cx="6.500" cy="18" r="2.500"/><circle cx="17.500" cy="16" r="2.500"/>',
 'radio': '<rect x="2.500" y="9" width="19" height="11.500" rx="2.500"/><path d="M6.500 9L17 3.500"/><circle cx="8" cy="14.750" r="2.600"/><path d="M14 13h4M14 16.500h.01M18 16.500h.01"/>',
 'play': '<path d="M7 4l13 8-13 8z" fill="#000"/>',
 'trash': '<path d="M4 7h16M9 7V4h6v3M6 7l1 13h10l1-13M10 11v6M14 11v6"/>',
 'leave': '<path d="M10 4H6a2 2 0 0 0-2 2v12a2 2 0 0 0 2 2h4M9 12h12M17 8l4 4-4 4"/>',
 'phone': '<rect x="7" y="2" width="10" height="20" rx="2"/><path d="M11 18h2"/>',
 'again': '<path d="M20 11a8 8 0 1 0-2.3 6.3M20 4v7h-7"/>',
 'stop': '<path d="M6 6l12 12M18 6L6 18"/>',
 'tap': '<path d="M9 11V5a2 2 0 0 1 4 0v6M13 11V9a2 2 0 0 1 4 0v5a6 6 0 0 1-6 6h-1a6 6 0 0 1-5-3l-2-4a1.5 1.5 0 0 1 2.6-1.5L9 14"/>',
 'up': '<path d="M6 15l6-6 6 6"/>',
 'low': '<path d="M6 9l6 6 6-6"/>',
 'globe': '<circle cx="12" cy="12" r="9"/><path d="M3 12h18M12 3a14 14 0 0 1 0 18M12 3a14 14 0 0 0 0 18"/>',
 'begin': '<path d="M7 4l13 8-13 8z" fill="#000"/>',
 'pick': '<rect x="3" y="8" width="18" height="8" rx="4"/>',
 'view': '<path d="M4 9V4h5M15 4h5v5M20 15v5h-5M9 20H4v-5"/>',
 'ring': '<path stroke-width="5.200" d="M12 4h.01M19.600 9.500h.01M16.700 18.500h.01M7.300 18.500h.01M4.400 9.500h.01"/>',
 'bars': '<path d="M4 7h16M4 12h16M4 17h16"/>',
 'weave': '<path d="M6 3v6M3 6h6"/><circle cx="18" cy="18" r="1"/>',
 'search': '<circle cx="11" cy="11" r="7"/><path d="M20 20l-3.8-3.8"/>',
 'apps': '<path stroke-width="3.2" d="M5 5h.01M12 5h.01M19 5h.01M5 12h.01M12 12h.01M19 12h.01M5 19h.01M12 19h.01M19 19h.01"/>',
 'calc': '<rect x="5" y="2" width="14" height="20" rx="2"/><path d="M8.5 6.5h7M8.5 11h.01M12 11h.01M15.5 11h.01M8.5 14.5h.01M12 14.5h.01M15.5 14.5h.01M8.5 18h.01M12 18h.01M15.5 18h.01"/>',
 'watch': '<circle cx="12" cy="13.5" r="7.5"/><path d="M12 9.5v4l2.5 1.5M10 2.5h4M12 2.5V6M18.5 6l1.5 1.5"/>',
 'timer': '<path d="M7 3h10M7 21h10M8 3v4l4 5-4 5v4M16 3v4l-4 5 4 5v4"/>',
 'tomato': '<circle cx="12" cy="14" r="7.5"/><path d="M12 6.5V3M12 6.5l-3-2M12 6.5l3-2"/>',
 'count': '<circle cx="12" cy="12" r="9"/><path d="M12 8v8M8 12h8"/>',
 'light': '<path d="M8 3h8v4l-2 3v10a1 1 0 0 1-1 1h-2a1 1 0 0 1-1-1V10L8 7zM8 7h8M12 13v2"/>',
 'term': '<rect x="2.5" y="4" width="19" height="16" rx="2.5"/><path d="M7 9.5l3 2.5-3 2.5M12.5 15h4.5"/>',
 'chat': '<path d="M4 5h16a1.5 1.5 0 0 1 1.5 1.5v9A1.5 1.5 0 0 1 20 17h-8l-4.5 3.5V17H4a1.5 1.5 0 0 1-1.5-1.5v-9A1.5 1.5 0 0 1 4 5zM8 11h.01M12 11h.01M16 11h.01"/>',
 'sky': '<path d="M7 19a4.5 4.5 0 0 1-.5-9 6.500 6.500 0 0 1 12.300 1.200A4 4 0 0 1 18 19z"/>',
 'star': '<path d="M12 3l2.700 5.800 6.300.8-4.600 4.300 1.200 6.300L12 17l-5.600 3.200 1.200-6.300L3 9.600l6.300-.8z" fill="#000"/>',
 'keys': '<rect x="2" y="6" width="20" height="13" rx="2.5"/><path d="M6 10h.01M10 10h.01M14 10h.01M18 10h.01M6 13h.01M18 13h.01M9.500 15.500h5"/>',
 'talk': '<path d="M12 3a3 3 0 0 1 3 3v6a3 3 0 0 1-6 0V6a3 3 0 0 1 3-3zM5 11a7 7 0 0 0 14 0M12 18v3"/>',
}
P.update({
 'note': '<path d="M6 3h9l4 4v13a1 1 0 0 1-1 1H6a1 1 0 0 1-1-1V4a1 1 0 0 1 1-1zM8.5 11h7M8.5 15h5"/>',
 'wave': '<path d="M3 10v4M7.500 7v10M12 3.500v17M16.500 7v10M21 10v4"/>',
 'todo': '<rect x="3.500" y="3.500" width="17" height="17" rx="4"/><path d="M8 12.200l3 3 5.500-6"/>',
 'cal': '<rect x="3" y="5" width="18" height="16" rx="2.500"/><path d="M3 10h18M8 2.500V6M16 2.500V6M8 14.500h.01M12 14.500h.01M16 14.500h.01"/>',
 'alarm': '<path d="M6 16v-5.500a6 6 0 0 1 12 0V16l1.800 2.500H4.200zM10 21.500h4"/>',
 'world': '<circle cx="12" cy="12" r="9"/><path d="M3 12h18M12 3a14 14 0 0 1 0 18M12 3a14 14 0 0 0 0 18"/>',
 'dice': '<rect x="3.500" y="3.500" width="17" height="17" rx="4"/><path d="M8 8h.01M16 8h.01M12 12h.01M8 16h.01M16 16h.01"/>',
 'moon': '<path d="M20 14.500A8.500 8.500 0 1 1 9.500 4a7 7 0 0 0 10.500 10.500z"/>',
 'plus': '<path d="M12 5v14M5 12h14"/>',
 'cut': '<path d="M3 3l18 18M2 9a15 15 0 0 1 4.300-2.700M10.500 5a15 15 0 0 1 11.500 4M5 13a10 10 0 0 1 4.800-2.600M15.500 10.900a10 10 0 0 1 3.500 2.100M8.500 16.500a5 5 0 0 1 6-.700M12 20h.01"/>',
 'open': '<circle cx="12" cy="12" r="8.500"/>',
 'warm': '<path d="M14 13.500V5a2.500 2.500 0 0 0-5 0v8.500a4.500 4.500 0 1 0 5 0zM11.500 9v8"/>',
 'rain': '<path d="M12 3v1.500M3 13a9 8.500 0 0 1 18 0zM12 13v5.500a2 2 0 0 0 4 0"/>',
 'drop': '<path d="M12 3c3.500 4 6 7 6 10.500a6 6 0 0 1-12 0C6 10 8.500 7 12 3z"/>',
 'wind': '<path d="M3 9h11a2.750 2.750 0 1 0-2.600-3.700M3 13.500h15.500a2.750 2.750 0 1 1-2.600 3.700M3 18h7.500"/>',
})
P['mic'] = P['talk']
# What a home has in it.
P.update({
 'house': '<path d="M3 11l9-7 9 7v9a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1z"/><path d="M8.400 13.600a5.200 5.200 0 0 1 7.200 0M12 17.300h.01"/>',
 'lamp': '<path d="M9 18h6M10 21h4M12 3a6 6 0 0 0-3.800 10.600c.7.6 1.300 1.500 1.300 2.400h5c0-.9.6-1.800 1.300-2.400A6 6 0 0 0 12 3z"/>',
 'cool': '<rect x="2.500" y="5" width="19" height="8" rx="2"/><path d="M6.500 9.500h11M7.500 16.500v2.500M12 16.500v3.500M16.500 16.500v2.500"/>',
 'blind': '<path d="M3 4h18M5 4v13h14V4M5 8.300h14M5 12.600h14M12 17v3.500"/>',
 'plug': '<path d="M8.500 3v4.500M15.500 3v4.500M6 7.500h12V11a6 6 0 0 1-12 0zM12 17v4"/>',
 'tv': '<rect x="2.500" y="4" width="19" height="13" rx="2"/><path d="M8 20.500h8"/>',
 'lock': '<rect x="5" y="11" width="14" height="10" rx="2"/><path d="M8 11V8a4 4 0 0 1 8 0v3"/>',
 'fan': '<circle cx="12" cy="12" r="1.600"/><path d="M12 10.400C9.500 8 9.500 3 13 3s4 4 .6 8M13.600 12c2.400-2.500 7.400-2.500 7.400 1s-4 4-8 .6M12 13.600c2.500 2.400 2.500 7.400-1 7.400s-4-4-.6-8M10.400 12C8 14.500 3 14.500 3 11s4-4 8-.6"/>',
 'robot': '<circle cx="12" cy="12" r="9"/><circle cx="12" cy="12" r="3"/><path d="M5 7.500c4-2.500 10-2.500 14 0"/>',
 'scene': '<rect x="3" y="4" width="18" height="16" rx="2"/><path d="M8 4v16M16 4v16M3 9.300h5M3 14.600h5M16 9.300h5M16 14.600h5"/>',
})
SIZES = {'house': [30], 'lamp': [34], 'cool': [34], 'blind': [34], 'plug': [34], 'tv': [34], 'lock': [34], 'fan': [34], 'robot': [34], 'scene': [34], 'warm': [22], 'rain': [22], 'drop': [22], 'wind': [22], 'note': [30], 'wave': [30], 'todo': [30], 'cal': [30], 'alarm': [30], 'world': [30], 'dice': [30], 'plus': [28], 'cut': [30], 'moon': [28], 'open': [28], 'sky': [30], 'star': [24], 'search': [36], 'chat': [40], 'timer': [30], 'tomato': [30], 'count': [30], 'light': [30], 'term': [30], 'home': [40], 'apps': [40], 'calc': [30], 'watch': [30], 'games': [40], 'media': [40], 'music': [30], 'radio': [30], 'large': [18], 'move': [24], 'size': [18], 'grid': [40], 'save': [40], 'slide': [40], 'power': [40], 'signal': [40], 'talk': [40], 'keys': [28], 'mic': [28], 'back': [36],
         'next': [28], 'down': [28], 'check': [28], 'wifi': [22], 'bolt': [18], 'up': [28], 'low': [28],
         'store': [28], 'shop': [40], 'net': [30], 'paint': [30], 'sun': [30], 'clock': [30], 'pad': [30], 'sound': [30], 'link': [30], 'box': [30], 'aim': [30], 'spin': [30], 'blue': [30], 'info': [30], 'play': [28], 'trash': [28], 'leave': [28], 'phone': [28], 'again': [28], 'stop': [28], 'tap': [28], 'bars': [24], 'ring': [28], 'pick': [24], 'view': [24], 'begin': [24], 'globe': [30], 'weave': [24]}

# The butter half of a two-tone icon: laid over the ink one, part for part, a hair wider so no ink shows at its edge.
SPOTS = {
 'house': '<path stroke-width="2.4" d="M8.400 13.600a5.200 5.200 0 0 1 7.200 0"/><path stroke-width="3.6" d="M12 17.300h.01"/>',
 'home': '<path stroke-width="2.4" d="M9 20.500v-6h6v6"/>',
 'shop': '<path stroke-width="2.4" d="M8.500 10.500V7a3.500 3.500 0 0 1 7 0v3.500"/>',
 'paint': '<path stroke-width="3.4" d="M7.5 12h.01M10 7.5h.01M15 7.5h.01"/>',
 'sun': '<circle cx="12" cy="12" r="4" fill="#000"/>',
 'globe': '<path stroke-width="2.4" d="M12 3a14 14 0 0 1 0 18M12 3a14 14 0 0 0 0 18"/>',
 'clock': '<path stroke-width="2.4" d="M12 7v5l3 2"/>',
 'pad': '<path stroke-width="3.2" d="M15.5 12h.01M18.5 12h.01"/><path d="M7 10v4M5 12h4"/>',
 'sound': '<path stroke-width="2.4" d="M16 9a4 4 0 0 1 0 6M18.5 6.5a8 8 0 0 1 0 11"/>',
 'net': '<path stroke-width="2.4" d="M8.5 16.5a5 5 0 0 1 7 0M12 20h.01"/>',
 'link': '<path stroke-width="2.4" d="M14 10a4 4 0 0 0-5.7 0l-3 3a4 4 0 0 0 5.7 5.7l1-1"/>',
 'box': '<path stroke-width="2.4" d="M3 7l9 4 9-4M12 11v10"/>',
 'aim': '<circle cx="12" cy="12" r="2.4" fill="#000"/>',
 'spin': '<path stroke-width="2.4" d="M15 2.6a9.800 9.800 0 0 1 6.400 6.400M21.900 4.900l-.5 4.100-4-.9M9 21.400a9.800 9.800 0 0 1-6.400-6.400M2.100 19.100l.5-4.100 4 .9"/>',
 'blue': '<path stroke-width="2.4" d="M12 12V3l5.500 4.500L12 12l5.500 4.500L12 21z"/>',
 'info': '<path stroke-width="2.6" d="M12 11v6M12 7.5h.01"/>',
 'note': '<path stroke-width="2.4" d="M8.500 11h7M8.500 15h5"/>',
 'wave': '<path stroke-width="2.4" d="M12 3.500v17"/>',
 'todo': '<path stroke-width="2.4" d="M8 12.200l3 3 5.500-6"/>',
 'cal': '<path stroke-width="3.2" d="M8 14.500h.01M12 14.500h.01M16 14.500h.01"/>',
 'alarm': '<path stroke-width="2.4" d="M10 21.500h4"/>',
 'world': '<path stroke-width="2.4" d="M12 3a14 14 0 0 1 0 18M12 3a14 14 0 0 0 0 18"/>',
 'dice': '<path stroke-width="3.4" d="M8 8h.01M16 8h.01M12 12h.01M8 16h.01M16 16h.01"/>',
 'sky': '<path stroke-width="2.4" d="M9 15.500h6"/>',
 'chat': '<path stroke-width="3.2" d="M8 11h.01M12 11h.01M16 11h.01"/>',
 'grid': '<rect x="14" y="3" width="7" height="7" rx="1.5" fill="#000"/>',
 'games': '<path stroke-width="3.2" d="M15.5 12h.01M18.5 12h.01"/><path d="M7 10v4M5 12h4"/>',
 'slide': '<path stroke-width="2.6" d="M1 14h6M9 8h6M17 16h6"/>',
 'radio': '<circle cx="8" cy="14.750" r="2.600" fill="#000"/>',
 'music': '<circle cx="6.500" cy="18" r="2.500" fill="#000"/><circle cx="17.500" cy="16" r="2.500" fill="#000"/>',
 'media': '<circle cx="6.500" cy="18" r="2.500" fill="#000"/><circle cx="17.500" cy="16" r="2.500" fill="#000"/>',
 'apps': '<path stroke-width="3.6" d="M19 5h.01M12 12h.01M5 19h.01"/>',
 'timer': '<path d="M9.5 6.5h5L12 9.5zM9.5 18.5L12 15.5l2.5 3z" fill="#000" stroke-width="1"/>',
 'tomato': '<path stroke-width="2.4" d="M12 6.5V3M12 6.5l-3-2M12 6.5l3-2"/>',
 'count': '<path stroke-width="2.4" d="M12 8v8M8 12h8"/>',
 'watch': '<path stroke-width="2.4" d="M12 9.5v4l2.5 1.5"/>',
 'light': '<path stroke-width="2.4" d="M8.5 7h7M12 13v2"/>',
 'term': '<path stroke-width="2.4" d="M7 9.5l3 2.5-3 2.5"/>',
 'calc': '<path stroke-width="2.4" d="M8.5 6.5h7"/><path stroke-width="2.6" d="M15.5 14.5h.01M15.5 18h.01"/>',
}


DOTS = bytearray()


def emit(name, w, h, data, cf, stride=None):
    """The dots of all of them go to one file, which is carried packed; here is only where each begins."""
    at = len(DOTS)
    DOTS.extend(data + bytes(-len(data) % 4))
    print(f'const lv_image_dsc_t {name} = {{.header = {{.magic = LV_IMAGE_HEADER_MAGIC, .cf = {cf}, .w = {w}, .h = {h}, '
          f'.stride = {stride or len(data)//h}}}, .data_size = {len(data)}, .data = foil_icon_px + {at}}};')


def draw(svg, w, h):
    return Image.open(io.BytesIO(cairosvg.svg2png(svg.encode(), output_width=w, output_height=h))).convert('RGBA')


print('/* Generated by tools/icons.py. */\n#include "lvgl.h"\n#include "../../core/assets.h"')
for name, sizes in SIZES.items():
    for size in sizes:
        svg = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#000" stroke-width="2" '
               f'stroke-linecap="round" stroke-linejoin="round">{P[name]}</svg>')
        emit(f'foil_icon_{name}', size, size, draw(svg, size, size).getchannel('A').tobytes(), 'LV_COLOR_FORMAT_A8')

for name, shape in SPOTS.items():
    svg = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#000" stroke-width="2.3" '
           f'stroke-linecap="round" stroke-linejoin="round">{shape}</svg>')
    size = SIZES[name][0]
    emit(f'foil_spot_{name}', size, size, draw(svg, size, size).getchannel('A').tobytes(), 'LV_COLOR_FORMAT_A8')

# The tail of a speech bubble, and its twin for the other side.
for name, path in (('left', 'M0 2C8 3 14 1 20 0V17C12 15 5 10 0 2z'), ('right', 'M20 2C12 3 6 1 0 0V17C8 15 15 10 20 2z')):
    svg = f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 20 18"><path d="{path}"/></svg>'
    emit(f'foil_tail_{name}', 20, 18, draw(svg, 20, 18).getchannel('A').tobytes(), 'LV_COLOR_FORMAT_A8')

# The ears a round button wears in the cat theme.
for name, path in (('left', 'M4 36C4 18 8 6 14 3c9 1 20 8 26 17z'), ('right', 'M40 36C40 18 36 6 30 3 21 4 10 11 4 20z')):
    svg = f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 44 38"><path d="{path}" stroke="#000" stroke-width="4" stroke-linejoin="round"/></svg>'
    emit(f'foil_ear_{name}', 44, 38, draw(svg, 44, 38).getchannel('A').tobytes(), 'LV_COLOR_FORMAT_A8')

# The mark keeps its own colours. The outline is drawn separately so a dark theme can recolour it.
mark = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="2 9 36 24"><rect x="4" y="11" width="32" height="20" rx="5" '
        'fill="#FFC23D"/><rect x="4" y="11" width="32" height="7" rx="3.5" fill="#FFE08A"/><rect x="4" y="11" width="32" '
        'height="20" rx="5" fill="none" stroke="#16161A" stroke-width="2"/></svg>')
im = draw(mark, 36, 24)
bgra = bytes(v for px in im.getdata() for v in (px[2], px[1], px[0], px[3]))
emit('foil_mark', 36, 24, bgra, 'LV_COLOR_FORMAT_ARGB8888')

# ---- the systems of the store, each a small machine in its own colours with one ink outline
O = 'stroke="#16161A" stroke-width="2.6" stroke-linejoin="round"'
SYSTEMS = {
 'gb': f'<rect x="14" y="5" width="36" height="54" rx="6" fill="#D9D7CF" {O}/><rect x="19" y="11" width="26" height="21" rx="3" fill="#55555E"/>'
       '<rect x="23" y="14" width="18" height="15" rx="1.5" fill="#9BBC0F"/><path d="M27 25v-5h3v-2h4v2h3v5z" fill="#306230"/>'
       '<path d="M24 37v9M19.500 41.500h9" stroke="#16161A" stroke-width="4.200" stroke-linecap="round"/><circle cx="37" cy="44" r="3.200" fill="#C2255C"/><circle cx="43.500" cy="39.500" r="3.200" fill="#C2255C"/>'
       '<path d="M28 53l4-2M35 53l4-2" stroke="#8A8983" stroke-width="2.400" stroke-linecap="round"/>',
 'gbc': f'<rect x="14" y="5" width="36" height="54" rx="8" fill="#8B5CF6" {O}/><path d="M14 13a8 8 0 0 1 8-8h8L14 26z" fill="#B79BFF"/><rect x="14" y="5" width="36" height="54" rx="8" fill="none" {O}/>'
        '<rect x="19" y="11" width="26" height="21" rx="4" fill="#16161A"/><rect x="23" y="14" width="18" height="15" rx="1.500" fill="#7DD3FC"/><path d="M23 29v-4l5-5 4 4 3-3 6 6v2z" fill="#22C55E"/><circle cx="37" cy="18" r="2" fill="#FFC23D"/>'
        '<path d="M24 37v9M19.500 41.500h9" stroke="#16161A" stroke-width="4.200" stroke-linecap="round"/><circle cx="37" cy="44" r="3.200" fill="#16161A"/><circle cx="43.500" cy="39.500" r="3.200" fill="#16161A"/>'
        '<path d="M30 53h.01M34 53h.01M38 53h.01" stroke="#16161A" stroke-width="2.600" stroke-linecap="round"/>',
 'nes': f'<rect x="4" y="18" width="56" height="28" rx="5" fill="#F4EDDC" {O}/><rect x="9" y="23" width="46" height="18" rx="3" fill="#A61E2B"/><path d="M4 18" {O}/>'
        '<path d="M18 26.500v11M12.500 32h11" stroke="#F4EDDC" stroke-width="4.600" stroke-linecap="round"/><path d="M29 35h3M35 35h3" stroke="#F4EDDC" stroke-width="3" stroke-linecap="round"/>'
        '<circle cx="44" cy="34" r="3.200" fill="#16161A" stroke="#F4EDDC" stroke-width="1.400"/><circle cx="50.500" cy="34" r="3.200" fill="#16161A" stroke="#F4EDDC" stroke-width="1.400"/><path d="M44 18c0-6 4-5 4-11" fill="none" stroke="#16161A" stroke-width="2.600" stroke-linecap="round"/>',
 'w4': f'<path d="M13 8h38a3 3 0 0 1 3 3v42l-5 4H15l-5-4V11a3 3 0 0 1 3-3z" fill="#C9CED6" {O}/><path d="M10 20l9-12h8L10 30zM40 8h7L31 24z" fill="#EEF1F5"/><path d="M13 8h38a3 3 0 0 1 3 3v42l-5 4H15l-5-4V11a3 3 0 0 1 3-3z" fill="none" {O}/>'
       '<rect x="17" y="19" width="30" height="25" rx="4" fill="#FFC23D" stroke="#16161A" stroke-width="2.200"/><path d="M27 26l-5 5.500 5 5.500M37 26l5 5.500-5 5.500" fill="none" stroke="#16161A" stroke-width="3" stroke-linecap="round" stroke-linejoin="round"/>'
       '<path d="M22 51h20" stroke="#16161A" stroke-width="2.600" stroke-linecap="round"/>',
 'music': f'<circle cx="32" cy="32" r="27" fill="#3A3A44" {O}/><circle cx="32" cy="32" r="21.500" fill="none" stroke="#565664" stroke-width="1.800"/><circle cx="32" cy="32" r="16.500" fill="none" stroke="#565664" stroke-width="1.800"/>'
          '<path d="M13 21a22 22 0 0 1 9-8M51 43a22 22 0 0 1-9 8" fill="none" stroke="#A9A9B8" stroke-width="3" stroke-linecap="round"/>'
          '<circle cx="32" cy="32" r="11.500" fill="#FF7033" stroke="#16161A" stroke-width="2.200"/><circle cx="32" cy="32" r="2.600" fill="#F4EDDC"/>',
 'apps': f'<rect x="8" y="8" width="21" height="21" rx="6" fill="#FFC83D" {O}/><rect x="35" y="8" width="21" height="21" rx="6" fill="#5BA8FF" {O}/><rect x="8" y="35" width="21" height="21" rx="6" fill="#59C98A" {O}/><rect x="35" y="35" width="21" height="21" rx="6" fill="#FF7033" {O}/>',
 'learn': f'<path d="M8 14c8-3 16-3 24 2 8-5 16-5 24-2v36c-8-3-16-3-24 2-8-5-16-5-24-2z" fill="#5BA8FF" {O}/><path d="M32 16v36" stroke="#16161A" stroke-width="2.600"/><path d="M14 24c4-1 8-1 12 1M14 32c4-1 8-1 12 1M38 25c4-2 8-2 12-1M38 33c4-2 8-2 12-1" fill="none" stroke="#F2F1EE" stroke-width="2.600" stroke-linecap="round"/>',
 'pet': f'<g fill="#FF8FA8" {O}><ellipse cx="13" cy="29" rx="6" ry="8"/><ellipse cx="25" cy="16" rx="6.500" ry="8.500"/><ellipse cx="39" cy="16" rx="6.500" ry="8.500"/><ellipse cx="51" cy="29" rx="6" ry="8"/><path d="M32 29c9 0 17 9 17 17 0 6-5 9-9 9-3 0-5-2-8-2s-5 2-8 2c-4 0-9-3-9-9 0-8 8-17 17-17z"/></g>',
 'explore': f'<circle cx="32" cy="32" r="26" fill="#59C98A" {O}/><circle cx="32" cy="32" r="18" fill="#F4EDDC" stroke="#16161A" stroke-width="2.200"/><path d="M43 21l-6 16-16 6 6-16z" fill="#F4EDDC" stroke="#16161A" stroke-width="2.600" stroke-linejoin="round"/><path d="M43 21l-6 16-10-10z" fill="#E5484D" stroke="#16161A" stroke-width="2.600" stroke-linejoin="round"/>',
 'media': f'<path d="M18 20L44 7" stroke="#16161A" stroke-width="3.200" stroke-linecap="round"/><rect x="5" y="19" width="54" height="37" rx="8" fill="#FF7033" {O}/><circle cx="22" cy="38" r="11" fill="#F4EDDC" stroke="#16161A" stroke-width="2.600"/><circle cx="22" cy="38" r="4" fill="#16161A"/><path d="M40 30h12" stroke="#16161A" stroke-width="3.200" stroke-linecap="round"/><circle cx="46" cy="43" r="5.500" fill="#FFC83D" stroke="#16161A" stroke-width="2.600"/>',
 'life': f'<circle cx="32" cy="32" r="26" fill="#FFC83D" {O}/><circle cx="32" cy="32" r="19" fill="#F4EDDC" stroke="#16161A" stroke-width="2.200"/><path d="M32 20v12l8 6" fill="none" stroke="#16161A" stroke-width="4" stroke-linecap="round" stroke-linejoin="round"/>',
}


def coloured(name, svg, side):
    """Colour in RGB565 and a plane of alpha: a third less than four bytes a dot, and nothing to convert when drawn."""
    im = draw(svg, side, side)
    colour, alpha = bytearray(), bytearray()
    for r, g, b, a in im.getdata():
        v = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3
        colour += bytes((v & 255, v >> 8))
        alpha.append(a)
    emit(name, side, side, bytes(colour + alpha), 'LV_COLOR_FORMAT_RGB565A8', side * 2)


for name, shape in SYSTEMS.items():
    coloured(f'foil_sys_{name}', f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64">{shape}</svg>', 52)

# The systems of the larger engines, for the tablet alone and so in a file of their own. As large as they are shown.
def machine(shape): return f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64">{shape}</svg>'


CROSS = lambda x, y, r, c: f'<path d="M{x} {y - r}v{2 * r}M{x - r} {y}h{2 * r}" stroke="{c}" stroke-width="{r * .95:.1f}" stroke-linecap="round"/>'
DOT = lambda x, y, r, c: f'<circle cx="{x}" cy="{y}" r="{r}" fill="{c}"/>'
MORE = {
 'gba': f'<path d="M12 15h40l8 7v18a10 10 0 0 1-10 9H14A10 10 0 0 1 4 40V22z" fill="#6D5BD0" {O}/><rect x="18" y="20" width="28" height="22" rx="2.500" fill="#16161A"/>'
        '<rect x="21" y="23" width="22" height="16" rx="1" fill="#7DD3FC"/><path d="M21 39v-5l6-5 5 4 4-3 7 6v3z" fill="#22C55E"/>' + CROSS(11.5, 31, 3.6, '#F2F1EE') + DOT(54, 29, 2.7, '#FFC23D') + DOT(50.5, 35, 2.7, '#FFC23D'),
 'snes': f'<path d="M18 17h28a15 15 0 1 1-11 25H29A15 15 0 1 1 18 17z" fill="#D9D7E0" {O}/><circle cx="46" cy="32" r="10.500" fill="#B4B0C4"/>'
         + CROSS(18, 32, 5.5, '#3A3A44') + DOT(46, 25.5, 3.2, '#3B82F6') + DOT(52.5, 32, 3.2, '#E5484D') + DOT(46, 38.5, 3.2, '#FFC23D') + DOT(39.5, 32, 3.2, '#22A55E'),
 'sms': f'<rect x="4" y="17" width="56" height="30" rx="3" fill="#6B7180" {O}/><path d="M5.500 26h53" stroke="#E5484D" stroke-width="3.400"/><rect x="25" y="30" width="26" height="11" rx="1.500" fill="#E5484D"/>'
        '<path d="M29 35.500h18" stroke="#F2F1EE" stroke-width="2.600" stroke-linecap="round"/>' + CROSS(14.5, 36.5, 4, '#F2F1EE'),
 'gg': f'<path d="M12 14h40a9 9 0 0 1 9 9v18a9 9 0 0 1-9 9H12a9 9 0 0 1-9-9V23a9 9 0 0 1 9-9z" fill="#565E70" {O}/><rect x="18" y="19" width="28" height="24" rx="3" fill="#5AB0FF"/><path d="M18 43v-7l8-6 7 6 5-4 8 6v5z" fill="#1D6FD1"/>'
       + CROSS(10.8, 32, 3.6, '#F2F1EE') + DOT(54, 28.5, 2.7, '#E5484D') + DOT(51.5, 35.5, 2.7, '#E5484D'),
 'pce': f'<rect x="9" y="10" width="46" height="44" rx="4" fill="#F4F1EA" {O}/><path d="M9 21h46" stroke="#16161A" stroke-width="2"/><rect x="17" y="26" width="30" height="9" rx="2" fill="#16161A"/>'
        '<path d="M21 30.500h22" stroke="#FF8A3D" stroke-width="2.800" stroke-linecap="round"/><rect x="15" y="41" width="12" height="6" rx="2" fill="#E5484D"/>' + DOT(47, 44, 3.4, '#8D95A5'),
 'lynx': f'<rect x="3" y="17" width="58" height="30" rx="9" fill="#4A4E59" {O}/><rect x="18" y="22" width="28" height="20" rx="2" fill="#16161A"/><rect x="20.500" y="24.500" width="23" height="15" rx="1" fill="#FFC23D"/>'
         '<path d="M20.500 39.500l7-8 5 5 4-4 7 7z" fill="#C2500F"/>' + CROSS(10.8, 32, 3.8, '#F2F1EE') + DOT(53.5, 26, 2.6, '#E5484D') + DOT(53.5, 38, 2.6, '#E5484D'),
}
own = bytearray()
heads = []
for name, shape in MORE.items():
    im = draw(machine(shape), 36, 36)
    pixels = list(im.getdata())
    heads.append(f'const lv_image_dsc_t foil_sys_{name} = {{.header = {{.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565A8, .w = 36, .h = 36, .stride = 72}}, '
                 f'.data_size = {36 * 36 * 3}, .data = foil_sys_px + {len(own)}}};')
    for r, g, b, a in pixels:
        v = ((r >> 3) << 11 | (g >> 2) << 5 | b >> 3) if a else 0
        own += bytes((v & 255, v >> 8))
    own += bytes(px[3] for px in pixels)
Path(__file__, '../../ui/assets/icons_sys.c').resolve().write_text(
    '/* Generated by tools/icons.py. Filled by foil_icons_start(). */\n#ifdef FOIL_TABLET\n#include "lvgl.h"\n#include "../../core/assets.h"\n'
    + '\n'.join(heads) + f'\nuint8_t foil_sys_px[{len(own)}] FOIL_ICON_ROOM;\nconst size_t foil_sys_px_size = sizeof foil_sys_px;\n#endif\n')
Path(__file__, '../../ui/assets/icons_sys.bin').resolve().write_bytes(own)

# ---- the sky, large for the weather and small for a line of words
CLOUD = '<path d="M17 47a11 11 0 0 1-1-22 16 16 0 0 1 30-3 12.500 12.500 0 0 1 2 25z" fill="#E8EBF0"/>'
LOW = '<path d="M17 40a10 10 0 0 1-1-20 15 15 0 0 1 28-3 11.500 11.500 0 0 1 3 23z" fill="#C3C9D4"/>'
RAYS = ''.join(f'<path d="M32 {a}v{b}" transform="rotate({t} 32 32)" stroke="#FFC23D" stroke-width="5" stroke-linecap="round"/>' for a, b, t in [(5, 6, k * 45) for k in range(8)])
SKY = {
 'clear': RAYS + '<circle cx="32" cy="32" r="13" fill="#FFC23D"/>',
 'night': '<path d="M42 41A21 21 0 0 1 24 11a22 22 0 1 0 29 29 21 21 0 0 1-11 1z" fill="#FFE08A"/><circle cx="46" cy="17" r="2.600" fill="#F2F1EE"/><circle cx="55" cy="27" r="1.800" fill="#F2F1EE"/>',
 'partly': '<circle cx="42" cy="22" r="13" fill="#FFC23D"/>' + CLOUD,
 'cloudy': '<path d="M30 36a9 9 0 0 1 0-18 13 13 0 0 1 24-2 10 10 0 0 1 2 20z" fill="#8D95A5"/>' + CLOUD,
 'fog': LOW + '<path d="M12 48h34M20 56h32" stroke="#8D95A5" stroke-width="5" stroke-linecap="round"/>',
 'rain': LOW + '<path d="M20 47l-3 9M32 47l-3 9M44 47l-3 9" stroke="#5AB0FF" stroke-width="5" stroke-linecap="round"/>',
 'snow': LOW + '<path d="M19 48h.01M32 48h.01M45 48h.01M25.500 57h.01M38.500 57h.01" stroke="#F2F1EE" stroke-width="7" stroke-linecap="round"/>',
 'storm': LOW + '<path d="M35 36l-10 13h8l-4 12 13-16h-8l4-9z" fill="#FFC23D"/>',
}
for name, shape in SKY.items():
    svg = f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64" fill="none">{shape}</svg>'
    coloured(f'foil_sky_{name}', svg, 84)
    coloured(f'foil_sky_{name}_s', svg, 30)

# ---- the five of the hub in other clothes: ink part, then butter part
CLOTHES = {
 'cat': {
  'chat': ('<path d="M4 20V6l5 3a9 9 0 0 1 6 0l5-3v8a8 6.500 0 0 1-16 0z"/><path d="M12 15.500v.5M10 17.500c1 .8 2-.2 2-.8 0 .6 1 1.600 2 .8"/>', '<path stroke-width="3.400" d="M8.700 12.500h.01M15.300 12.500h.01"/>'),
  'grid': ('<path d="M3 12c4-6 10-6 14 0-4 6-10 6-14 0zM17 12l4.500-4v8z"/>', '<path stroke-width="3.200" d="M7.500 11h.01"/><path d="M11.500 9.500c1 1.500 1 3.500 0 5"/>'),
  'games': ('<circle cx="11.500" cy="11.500" r="8.500"/><path d="M17 18c1.500 2 3 2.500 5 2"/>', '<path d="M5 7.500c5 0 9 3 11 9M8.500 4c5 1.500 8.500 5 10 9.500M3.500 12.500c3.500.5 6 2.500 7 6"/>'),
  'slide': ('<path d="M12 3a7 7 0 0 1 7 7v4l2 4H3l2-4v-4a7 7 0 0 1 7-7z"/>', '<path stroke-width="4" d="M12 20.500h.01"/><path d="M8.500 13.500h7"/>'),
  'apps': ('<path d="M12 12c3 0 5.500 3 5.500 5.500S15.500 21 12 20c-3.500 1-5.500 0-5.500-2.500S9 12 12 12z"/>', '<path stroke-width="4.400" d="M4.500 11h.01M9 6h.01M15 6h.01M19.500 11h.01"/>'),
 },
 'radar': {
  'chat': ('<path d="M12 12v9M8 21h8M7.500 16.500a6.500 6.500 0 0 1 0-9M16.500 16.500a6.500 6.500 0 0 0 0-9M4.500 19a10 10 0 0 1 0-14M19.500 19a10 10 0 0 0 0-14"/>', '<path stroke-width="5" d="M12 12h.01"/>'),
  'grid': ('<circle cx="12" cy="12" r="9.500"/><path d="M12 2.500v19M2.500 12h19"/>', '<path stroke-width="4.600" d="M16.500 8h.01M7.500 15.500h.01"/>'),
  'games': ('<circle cx="12" cy="12" r="9.500"/><circle cx="12" cy="12" r="4.500"/>', '<path stroke-width="4.600" d="M12 12h.01"/><path d="M12 2.500v3M12 18.500v3M2.500 12h3M18.500 12h3"/>'),
  'slide': ('<circle cx="12" cy="13" r="8.500"/><path d="M9.500 1.800h5M12 2v2.500"/>', '<path d="M12 13l3.500-4"/><path stroke-width="4" d="M12 13h.01"/>'),
  'apps': ('<path d="M12 2.500l8.500 4.800v9.400L12 21.500l-8.500-4.800V7.300z"/>', '<path stroke-width="4.200" d="M12 8h.01M8.500 14h.01M15.500 14h.01"/>'),
 },
}
for wear, icons in CLOTHES.items():
    for name, parts in icons.items():
        for part, shape in zip(('icon', 'spot'), parts):
            svg = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#000" stroke-width="2" '
                   f'stroke-linecap="round" stroke-linejoin="round">{shape}</svg>')
            emit(f'foil_{part}_{wear}_{name}', 40, 40, draw(svg, 40, 40).getchannel('A').tobytes(), 'LV_COLOR_FORMAT_A8')

# One size for the array and the file.
print(f'/* Filled by foil_icons_start(). */\nuint8_t foil_icon_px[{len(DOTS)}] FOIL_ICON_ROOM;\nconst size_t foil_icon_px_size = sizeof foil_icon_px;')
Path(__file__, '../../ui/assets/icons.bin').resolve().write_bytes(DOTS)

# ---- the apps on their cards, for the wide screen alone and so in a file of their own
BIG = 46
OWN = {
 'piano': ('<rect x="3" y="4" width="18" height="16" rx="2"/><path d="M9 13v7M15 13v7"/>', '<path stroke-width="3.4" d="M9 5.500v6M15 5.500v6"/>'),
 'news': ('<path d="M4 5h13v14H6a2 2 0 0 1-2-2zM17 9h3v8a2 2 0 0 1-2 2h-1"/>', '<path stroke-width="2.4" d="M7.500 9h6M7.500 12.500h6M7.500 16h3.500"/>'),
 'files': ('<path d="M3 7a2 2 0 0 1 2-2h4l2 2.500h8a2 2 0 0 1 2 2V17a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"/>', '<path stroke-width="2.4" d="M12 16v-5M9.800 13l2.200-2.200 2.200 2.200"/>'),
}
APPS = ['note', 'wave', 'todo', 'alarm', 'cal', 'world', 'timer', 'watch', 'tomato', 'count', 'sky', 'calc', 'news', 'files', 'term', 'dice', 'paint', 'piano', 'radio']
lines, dots = [], bytearray()
for name in APPS:
    for part, shape, wide in zip(('big', 'bigspot'), OWN.get(name) or (P[name], SPOTS[name]), (1.8, 2.1)):
        svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#000" stroke-width="{wide}" '
               f'stroke-linecap="round" stroke-linejoin="round">{shape}</svg>')
        lines.append(f'const lv_image_dsc_t foil_{part}_{name} = {{.header = {{.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8, .w = {BIG}, .h = {BIG}, '
                     f'.stride = {BIG}}}, .data_size = {BIG * BIG}, .data = px + {len(dots)}}};')
        dots += draw(svg, BIG, BIG).getchannel('A').tobytes()
rows = '\n'.join(','.join(map(str, dots[i:i + 46])) + ',' for i in range(0, len(dots), 46))
Path(__file__, '../../ui/assets/icons_big.c').resolve().write_text(
    '/* Generated by tools/icons.py. */\n#ifdef FOIL_TABLET\n#include "lvgl.h"\n#include "icons_big.h"\n'
    f'static const uint8_t px[{len(dots)}] = {{\n{rows}\n}};\n' + '\n'.join(lines) + '\n#endif\n')
Path(__file__, '../../ui/assets/icons_big.h').resolve().write_text(
    '/* Generated by tools/icons.py: the ink of every app\'s picture, and the butter laid over it. */\n#pragma once\n'
    + '\n'.join(f'extern const lv_image_dsc_t foil_big_{n}, foil_bigspot_{n};' for n in APPS) + '\n')
