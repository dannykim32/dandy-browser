const marker = document.getElementById('marker');
const result = document.getElementById('result');
async function read() {
 const value = (await chrome.storage.local.get('marker')).marker || '';
 marker.value = value;
 result.textContent = 'Stored marker: ' + (value || '(empty)');
}
document.getElementById('save').addEventListener('click', async () => {
 await chrome.storage.local.set({marker: marker.value});
 await read();
});
read();
